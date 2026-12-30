// Included by SceneRenderer. The depth hierarchy is built after both visibility passes.
static Status prepareSSR(RasterLesson& app, ScreenReflections& ssr, bool temporalHiZ)
{
    if (!(ssr.nearPlane > 0 && ssr.maxDistance > 0 && ssr.thickness > 0))
        return fail(ErrorKind::InvalidState, "Expected positive SSR near plane, distance and thickness");

    if (!(ssr.historyWeight >= 0.f && ssr.historyWeight < 1.f && ssr.spatialStrength >= 0.f &&
          std::isfinite(ssr.spatialStrength)))
        return fail(ErrorKind::InvalidState, "Expected SSR history weight in [0,1) and nonnegative spatial strength");

    auto& t = ssr.targets;
    if (!t.pyramid)
    {
        if (!supportsDepthPyramid(app))
            return fail(ErrorKind::Unsupported, "SSR requires an R32F depth pyramid");
        EX_TRY(allocatePyramid(app, t.pyramid, true));
        EX_ASSIGN(t.response, app.texture(app.color->extent, VK_FORMAT_R8G8B8A8_UNORM));
        EX_ASSIGN(t.normals, app.texture(app.color->extent, VK_FORMAT_R8G8B8A8_UNORM));
        EX_ASSIGN(t.specular, app.texture(app.color->extent));
        EX_ASSIGN(t.resolved, app.texture(app.color->extent));
    }
    // Temporal Hi-Z already renders into a sampleable depth attachment.
    if (!temporalHiZ && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
    if (ssr.filter != ScreenReflections::Filter::None && !t.receiver)
    {
        EX_ASSIGN(t.receiver, app.texture(app.color->extent));
        EX_ASSIGN(t.history[0], app.texture(app.color->extent));
    }
    if (ssr.filter == ScreenReflections::Filter::Temporal && !t.history[1])
        EX_ASSIGN(t.history[1], app.texture(app.color->extent));
    return {};
}

// Resolve resets before rasterization so the motion target and the temporal
// pass always agree on which previous frame, if any, can be sampled.
void prepareSSRHistory(RasterLesson& app, const InstancedScene& scene, const Environment& env,
                       ScreenReflections& ssr, const Params& p, bool showCascades, bool jittered,
                       const AmbientOcclusion* ao, const ContactShadows* contacts,
                       const GlobalIllumination* gi) const
{
    if (ssr.filter != ScreenReflections::Filter::Temporal)
    {
        ssr.resetHistory();
        return;
    }

    auto& t = ssr.targets;
    const ScreenReflections::HistoryKey key{
        &scene, scene.staticRevision, p.sun, p.probeFrame,
        {ssr.nearPlane, ssr.maxDistance, ssr.thickness, env.intensity},
        p.shadowFilter, p.probes, showCascades, ssr.usesMotion(), jittered, ao ? ao->settings() : vec4(0.f),
        contacts ? contacts->settings() : vec4(0.f), env.cloudLighting(), specularAA, parallaxSettings(), scene.packedLights,
        scene.localShadowWeight(), scene.emission.parameters(), gi ? gi->settings() : vec4(0.f),
        weather.settings(), leaves.settings()};
    if (app._cameraCut || env.refreshed || t.key != key)
        ssr.resetHistory();
    t.key = key;
}

static Status denoiseSSR(RasterLesson& app, ScreenReflections& ssr, Texture* depth, Texture* trace, Params p)
{
    auto& t = ssr.targets;
    app.sample(trace);
    auto* filtered = trace;
    auto* motion = ssr.usesMotion() ? t.motion : t.response; // Valid descriptor for camera-only mode.
    const bool temporal = ssr.filter == ScreenReflections::Filter::Temporal;
    if (temporal)
    {
        // History stores the signed specular correction before spatial filtering.
        // On a cut bind valid images but invalidate reprojection with a zero matrix.
        const auto index = t.frames & 1;
        filtered = t.history[index];
        auto* previous = t.frames ? t.history[index ^ 1] : trace;
        auto* receiver = t.frames ? t.receiver : trace;
        struct Reprojection
        {
            mat4 inverseVP, previousVP;
            vec4 filterParams;
        };
        const Reprojection frame{p.inverseVP, t.frames ? t.previousVP : mat4(0.f),
                                 {ssr.historyWeight, float(t.frames && ssr.usesMotion()), 0.f, 0.f}};
        filtered->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
        const ReflectionHistory history{.response = t.response, .normals = t.normals, .receiver = receiver,
                                        .depth = depth, .trace = trace, .previous = previous,
                                        .motion = motion, .output = filtered};
        EX_TRY(app.run(RasterLesson::Kernel<Reprojection>{"BistroGltfSSRTemporal.comp", frame}, history.inputs(),
                       (app.color->extent.width + 7) / 8, (app.color->extent.height + 7) / 8));
        app.sample(filtered);
    }

    // Temporal has consumed both the raw trace and the previous receiver. Reuse
    // their storage for the HDR result and the new depth/normal/roughness tuple.
    p.settings = {ssr.spatialStrength, float(ssr.showConfidence),
                  float(ssr.usesMotion() && ssr.showMotion), ssr.motionScale};
    Inputs inputs{.textures = {t.response, t.normals, app.color, depth, filtered}, .cube = motion};
    EX_ASSIGN(inputs.constants, app.writeParameters(p));
    EX_TRY(app.begin({t.resolved, t.receiver}));
    auto result = app.fullscreen("BistroGltfSSRSpatial.frag", inputs);
    app.end();
    if (!result)
        return result;
    app.sample(t.receiver);
    if (temporal)
    {
        t.previousVP = p.vp;
        ++t.frames;
    }
    return {};
}

static Status resolveSSR(RasterLesson& app, ScreenReflections& ssr, Texture* depth, Params p)
{
    const auto& t = ssr.targets;
    EX_TRY(buildDepthPyramid(app, depth, t.pyramid, true));
    app.sampleTogether({t.response, t.normals, t.specular, app.color});
    if (ssr.usesMotion())
        app.sample(t.motion);
    const bool filtered = ssr.filter != ScreenReflections::Filter::None;
    auto* trace = ssr.filter == ScreenReflections::Filter::Spatial ? t.history[0] : t.resolved;
    trace->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);

    p.settings = {ssr.maxDistance, ssr.nearPlane, filtered ? 1.f : ssr.showConfidence ? -1.f : 0.f, ssr.thickness};
    const Inputs inputs{.textures = {t.response, t.normals, t.specular, depth, app.color},
                        .cube = t.pyramid, .output = trace, .sync = ComputeSync::ImageTransition};
    EX_TRY(app.run(RasterLesson::Kernel<Params>{"BistroGltfSSR.comp", p}, inputs,
                   (app.color->extent.width + 7) / 8, (app.color->extent.height + 7) / 8));
    if (filtered)
        EX_TRY(denoiseSSR(app, ssr, depth, trace, p));
    app.result = t.resolved;
    return {};
}
