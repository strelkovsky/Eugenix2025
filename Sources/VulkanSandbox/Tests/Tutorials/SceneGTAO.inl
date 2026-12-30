// Included by SceneRenderer. The opaque raster pass supplies full-resolution
// normals, indirect diffuse radiance and (for temporal accumulation) motion.
Status prepareGTAO(RasterLesson& app, const InstancedScene& scene, AmbientOcclusion& ao,
                     bool temporalHiZ, bool reflections, bool jittered, float focalPixels) const
{
    if (!(ao.radius > 0.f && std::isfinite(ao.radius) && focalPixels > 0.f && std::isfinite(focalPixels) &&
          ao.strength >= 0.f && ao.strength <= 1.f && ao.historyWeight >= 0.f && ao.historyWeight < 1.f))
        return fail(ErrorKind::InvalidState, "Invalid GTAO radius, projection, strength or history weight");

    auto& t = ao.targets;
    const AmbientOcclusion::Key key{&scene, scene.staticRevision, scene.graph.size(), ao.radius,
                                    jittered, reflections, specularAA, parallaxDepth};
    if (app._cameraCut || !ao.temporal || t.key != key)
        ao.resetHistory();
    t.key = key;

    if (!temporalHiZ && !reflections && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
    if (!reflections && !t.normals)
        EX_ASSIGN(t.normals, app.texture(app.color->extent, VK_FORMAT_R8G8B8A8_UNORM));
    if (!t.indirect)
        EX_ASSIGN(t.indirect, app.texture(app.color->extent));

    const VkExtent2D half{(app.color->extent.width + 1) / 2, (app.color->extent.height + 1) / 2};
    if (!t.raw)
        EX_ASSIGN(t.raw, app.texture(half));
    if (ao.temporal && !t.history[t.frames & 1])
        EX_ASSIGN(t.history[t.frames & 1], app.texture(half));
    return {};
}

// Both visibility effects remove only their own lighting term. Each load
// depends on the preceding color writes, including the other effect's blend.
static Status blendLighting(RasterLesson& app, const char* shader, const Inputs& inputs, bool show)
{
    app.barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    EX_TRY(app.begin({app.color}, nullptr, !show));
    auto result = app.fullscreen(shader, inputs, {}, show ? Blend::Opaque : Blend::Add);
    app.end();
    return result;
}

static Status resolveGTAO(RasterLesson& app, AmbientOcclusion& ao, Texture* depth, Texture* normals,
                            Texture* motion, float focalPixels, Params p)
{
    auto& t = ao.targets;
    app.sampleTogether({depth, normals, t.indirect});
    p.settings = {ao.radius, focalPixels, float(t.frames % 8), 0.f};
    Inputs trace{.textures = {nullptr, normals, nullptr, depth}};
    EX_ASSIGN(trace.constants, app.writeUniforms(&p, sizeof(p)));
    EX_TRY(app.begin({t.raw}));
    auto traced = app.fullscreen("BistroGTAO.frag", trace);
    app.end();
    if (!traced)
        return traced;
    app.sample(t.raw);

    auto* filtered = t.raw;
    if (ao.temporal)
    {
        app.sample(motion);
        const auto write = t.frames & 1;
        auto* previous = t.frames ? t.history[write ^ 1] : t.raw;
        const float weight = std::min(ao.historyWeight, float(t.frames) / (float(t.frames) + 1.f));
        const vec4 temporal(weight, 0, 0, 0);
        Inputs history{.textures = {motion, nullptr, nullptr, depth, t.raw, previous}};
        EX_ASSIGN(history.constants, app.writeUniforms(&temporal, sizeof(temporal)));
        filtered = t.history[write];
        EX_TRY(app.begin({filtered}));
        auto accumulated = app.fullscreen("BistroGltfGTAOTemporal.frag", history);
        app.end();
        if (!accumulated)
            return accumulated;
        app.sample(filtered);
        t.previousVP = p.vp;
        ++t.frames;
    }

    // Subtract only the occluded part of indirect diffuse before SSR traces
    // the scene. The signed floating-point blend leaves HDR coverage intact.
    p.settings = {ao.strength, float(ao.show), 0.f, 0.f};
    Inputs resolve{.textures = {t.indirect, normals, nullptr, depth, filtered}};
    EX_ASSIGN(resolve.constants, app.writeUniforms(&p, sizeof(p)));
    return blendLighting(app, "BistroGltfGTAOResolve.frag", resolve, ao.show);
}
