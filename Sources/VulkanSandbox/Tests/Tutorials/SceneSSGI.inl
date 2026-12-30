// Included by SceneRenderer. Share the opaque depth, normals and motion when available.
static Status prepareSSGI(RasterLesson& app, GlobalIllumination& gi, bool temporalHiZ,
                            bool sharedSurface, float focalPixels)
{
    if (!(gi.radius > 0.f && std::isfinite(gi.radius) && focalPixels > 0.f && std::isfinite(focalPixels) &&
          gi.strength >= 0.f && std::isfinite(gi.strength) && gi.historyWeight >= 0.f && gi.historyWeight < 1.f))
        return fail(ErrorKind::InvalidState, "Invalid SSGI radius, projection, strength or history weight");

    auto& t = gi.targets;
    const auto full = app.color->extent;
    if (!temporalHiZ && !sharedSurface && !t.depth)
        EX_ASSIGN(t.depth, app.texture(full, VK_FORMAT_D32_SFLOAT));
    if (!sharedSurface && !t.normals)
        EX_ASSIGN(t.normals, app.texture(full, VK_FORMAT_R8G8B8A8_UNORM));
    if (!t.receiver)
        EX_ASSIGN(t.receiver, app.texture(full, VK_FORMAT_R8G8B8A8_UNORM));

    const VkExtent2D half{(full.width + 1) / 2, (full.height + 1) / 2};
    if (!t.raw)
        EX_ASSIGN(t.raw, app.texture(half));
    if (!t.history[t.frames & 1])
        EX_ASSIGN(t.history[t.frames & 1], app.texture(half));
    return {};
}

static Status resolveSSGI(RasterLesson& app, GlobalIllumination& gi, Texture* depth, Texture* normals,
                            Texture* motion, float focalPixels, Params p)
{
    auto& t = gi.targets;
    // Read opaque HDR once, after visibility corrections and before the additive resolve.
    app.sampleTogether({depth, normals, t.receiver, app.color});
    p.settings = {gi.radius, focalPixels, float(t.frames % 64), 8.f};
    Inputs trace{.textures = {nullptr, normals, nullptr, depth, app.color}};
    EX_ASSIGN(trace.constants, app.writeUniforms(&p, sizeof(p)));
    EX_TRY(app.begin({t.raw}));
    auto traced = app.fullscreen("BistroGltfSSGITrace.frag", trace);
    app.end();
    if (!traced)
        return traced;
    app.sample(t.raw);

    // The spatial filter also runs on the first frame and in spatial-only mode.
    if (gi.temporal)
        app.sample(motion);
    const auto write = t.frames & 1;
    auto* previous = t.frames ? t.history[write ^ 1] : t.raw;
    auto* filtered = t.history[write];
    const float weight = std::min(gi.historyWeight, float(t.frames) / (float(t.frames) + 1.f));
    const vec4 temporal(weight, 0, 0, 0);
    Inputs filter{.textures = {gi.temporal ? motion : t.raw, normals, nullptr, depth, t.raw, previous}};
    EX_ASSIGN(filter.constants, app.writeUniforms(&temporal, sizeof(temporal)));
    EX_TRY(app.begin({filtered}));
    auto denoised = app.fullscreen("BistroGltfSSGIFilter.frag", filter);
    app.end();
    if (!denoised)
        return denoised;
    app.sample(filtered);

    // Reciprocal view depth is linear in Vulkan device Z for the perspective camera.
    const float nearW = p.inverseVP[3].w;
    const float farW = nearW + p.inverseVP[2].w;
    p.settings = {nearW, farW, gi.strength, float(gi.show)};
    Inputs resolve{.textures = {t.receiver, normals, nullptr, depth, filtered}};
    EX_ASSIGN(resolve.constants, app.writeUniforms(&p, sizeof(p)));
    EX_TRY(blendLighting(app, "BistroGltfSSGIResolve.frag", resolve, gi.show));
    if (gi.temporal)
    {
        t.previousVP = p.vp;
        ++t.frames;
    }
    return {};
}
