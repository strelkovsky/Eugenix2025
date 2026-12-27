// Included by SceneRenderer. The depth hierarchy is built after both visibility passes.
static Result<> prepareSSR(RasterLesson& app, ScreenReflections& ssr, bool temporal)
{
    if (!(ssr.nearPlane > 0 && ssr.maxDistance > 0 && ssr.thickness > 0))
        return fail(ErrorKind::InvalidState, "Expected positive SSR near plane, distance and thickness");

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
    if (!temporal && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.extent, VK_FORMAT_D32_SFLOAT));
    return {};
}

static Result<> resolveSSR(RasterLesson& app, const ScreenReflections& ssr, Texture* depth, Params p)
{
    const auto& t = ssr.targets;
    EX_TRY(buildDepthPyramid(app, depth, t.pyramid, true));
    app.sampleTogether({t.response, t.normals, t.specular, app.color});
    t.resolved->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);

    // Keep XY in render-target coordinates. Presentation flips Y after compositing.
    mat4 toVulkan(1.f);
    toVulkan[2][2] = toVulkan[3][2] = .5f;
    p.inverseVP = inverse(toVulkan * p.vp);
    p.settings = {ssr.maxDistance, ssr.nearPlane, ssr.showConfidence ? -1.f : 0.f, ssr.thickness};
    app.bindings = {.textures = {t.response, t.normals, t.specular, depth, app.color},
                    .cube = t.pyramid, .output = t.resolved, .sync = ComputeSync::ImageTransition};
    EX_TRY(app.run(RasterLesson::Kernel<Params>{"BistroGltfSSR.comp", p},
                   (app.extent.width + 7) / 8, (app.extent.height + 7) / 8));
    app.result = t.resolved;
    return {};
}
