// Included by SceneRenderer. The depth hierarchy is built after both visibility passes.
static Result<> prepareSSR(RasterLesson& app, ScreenReflections& ssr, bool temporalHiZ)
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
        EX_ASSIGN(t.response, app.texture(app.extent, VK_FORMAT_R8G8B8A8_UNORM));
        EX_ASSIGN(t.normals, app.texture(app.extent, VK_FORMAT_R8G8B8A8_UNORM));
        EX_ASSIGN(t.specular, app.texture(app.extent));
        EX_ASSIGN(t.resolved, app.texture(app.extent));
    }
    // Temporal Hi-Z already renders into a sampleable depth attachment.
    if (!temporalHiZ && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.extent, VK_FORMAT_D32_SFLOAT));
    if (ssr.filter != ScreenReflections::Filter::None && !t.receiver)
    {
        EX_ASSIGN(t.receiver, app.texture(app.extent));
        EX_ASSIGN(t.history[0], app.texture(app.extent));
    }
    if (ssr.filter == ScreenReflections::Filter::Temporal && !t.history[1])
        EX_ASSIGN(t.history[1], app.texture(app.extent));
    return {};
}

// Resolve resets before rasterization so the motion target and the temporal
// pass always agree on which previous frame, if any, can be sampled.
static Result<> prepareSSRHistory(RasterLesson& app, const InstancedScene& scene, const Environment& env,
                                  ScreenReflections& ssr, const Params& p, bool showCascades)
{
    if (ssr.filter != ScreenReflections::Filter::Temporal)
    {
        ssr.resetHistory();
        return {};
    }

    auto& t = ssr.targets;
    const ScreenReflections::HistoryKey key{
        &scene, scene.staticRevision, p.sun, p.probeFrame,
        {ssr.nearPlane, ssr.maxDistance, ssr.thickness, env.intensity},
        p.shadowFilter, p.probes, showCascades, ssr.usesMotion()};
    if (app._cameraCut || env.refreshed || t.key != key)
        ssr.resetHistory();
    t.key = key;
    if (!ssr.usesMotion())
        return {};

    if (!t.motion)
    {
        if (!supportsMotion(app))
            return fail(ErrorKind::Unsupported, "Motion vectors require five color attachments");
        EX_ASSIGN(t.motion, app.texture(app.extent));
    }

    const size_t count = scene.graph.size();
    if (ssr.previousWorld.size() != count)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
        // Float IDs are exact up to 2^24, independent of the transform's mirror sign.
        if (count > (1u << 24) || count > props.limits.maxStorageBufferRange / sizeof(mat4))
            return fail(ErrorKind::Unsupported, "Motion transform stream exceeds node or SSBO limits");
        const auto bytes = count * sizeof(mat4);
        if (!ssr.previousTransforms || ssr.previousTransforms->size() < bytes)
            EX_ASSIGN(ssr.previousTransforms, app.frameStorage(bytes));
        ssr.previousWorld.resize(count, mat4(0.f));
        ssr.resetHistory();
    }
    return ssr.previousTransforms->write(ssr.previousWorld.data(), count * sizeof(mat4));
}

static Result<> denoiseSSR(RasterLesson& app, ScreenReflections& ssr, Texture* depth, Texture* trace, Params p)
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
                                 {ssr.historyWeight, float(ssr.usesMotion()), 0.f, 0.f}};
        filtered->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
        app.bindings = {.textures = {t.response, t.normals, receiver, depth, trace, previous},
                        .cube = motion, .output = filtered, .sync = ComputeSync::ImageTransition};
        EX_TRY(app.run(RasterLesson::Kernel<Reprojection>{"BistroGltfSSRTemporal.comp", frame},
                       (app.extent.width + 7) / 8, (app.extent.height + 7) / 8));
        app.sample(filtered);
    }

    // Temporal has consumed both the raw trace and the previous receiver. Reuse
    // their storage for the HDR result and the new depth/normal/roughness tuple.
    p.settings = {ssr.spatialStrength, float(ssr.showConfidence),
                  float(ssr.usesMotion() && ssr.showMotion), ssr.motionScale};
    Inputs inputs{.textures = {t.response, t.normals, app.color, depth, filtered}, .cube = motion};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    app.begin({t.resolved, t.receiver});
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

static Result<> resolveSSR(RasterLesson& app, ScreenReflections& ssr, Texture* depth, Params p)
{
    const auto& t = ssr.targets;
    EX_TRY(buildDepthPyramid(app, depth, t.pyramid, true));
    app.sampleTogether({t.response, t.normals, t.specular, app.color});
    if (ssr.usesMotion())
        app.sample(t.motion);
    const bool filtered = ssr.filter != ScreenReflections::Filter::None;
    auto* trace = ssr.filter == ScreenReflections::Filter::Spatial ? t.history[0] : t.resolved;
    trace->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);

    // Keep XY in render-target coordinates. Presentation flips Y after compositing.
    mat4 toVulkan(1.f);
    toVulkan[2][2] = toVulkan[3][2] = .5f;
    p.inverseVP = inverse(toVulkan * p.vp);
    p.settings = {ssr.maxDistance, ssr.nearPlane, filtered ? 1.f : ssr.showConfidence ? -1.f : 0.f, ssr.thickness};
    app.bindings = {.textures = {t.response, t.normals, t.specular, depth, app.color},
                    .cube = t.pyramid, .output = trace, .sync = ComputeSync::ImageTransition};
    EX_TRY(app.run(RasterLesson::Kernel<Params>{"BistroGltfSSR.comp", p},
                   (app.extent.width + 7) / 8, (app.extent.height + 7) / 8));
    if (filtered)
        EX_TRY(denoiseSSR(app, ssr, depth, trace, p));
    app.result = t.resolved;
    return {};
}
