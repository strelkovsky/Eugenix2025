// Included by SceneRenderer.
static mat4 waterMirror(float level)
{
    mat4 mirror(1.f);
    mirror[1][1] = -1.f;
    mirror[3][1] = 2.f * level;
    return mirror;
}

// Use a separate LOD0 list, including moving objects. The main view's Hi-Z,
// indirect commands and visible instances are invalid for the reflected eye.
Result<> captureWater(RasterLesson& app, InstancedScene& scene, Texture* lighting,
                      const Environment* env, Params& p)
{
    auto& targets = scene.waterTargets;
    const bool created = !targets.planar;
    if (created)
    {
        const VkExtent2D half{(app.color->extent.width + 1) / 2, (app.color->extent.height + 1) / 2};
        EX_ASSIGN(targets.planar, app.texture(half, hdr));
        EX_ASSIGN(targets.planarDepth, app.texture(half, depthFormat));
    }

    // A second reflection in clip X restores winding without changing the
    // normal matrix or the mirrored-transform flag of individual objects.
    constexpr float scale = .84f;
    mat4 projection(1.f);
    projection[0][0] = -scale;
    projection[1][1] = scale;
    Params reflected = p;
    reflected.eye.y = 2.f * p.water.x - p.eye.y;
    reflected.vp = projection * p.vp * waterMirror(p.water.x);
    reflected.climate.w = std::min(p.climate.w, 1.f);
    reflected.settings.w = 0.f;
    reflected.shafts = materialSampling(0.f, app.materialAnisotropy);

    CaptureList list;
    EX_TRY(prepareCaptureList(app, scene, list, scene.waterStream, false, &reflected));
    surface.program.fragment = env ? "BistroGltfPlanarIBL.frag" : "BistroGltfPlanar.frag";
    surface.params = reflected;
    app.select(scene.mesh);
    app.use(surface);
    app.bindings.instances = list.stream;

    const auto background = app.background;
    app.clearColor(0, 0, 0, 0);
    app.begin({targets.planar}, targets.planarDepth);
    app.background = background;
    targets.draws = 0;
    auto captured = drawCaptureList(app, scene, list, reflected, false, lighting, &targets.draws);
    app.end();
    if (!captured)
        return captured;
    app.sample(targets.planar);
    p.waterOptics.w = scale;
    if (created)
        std::printf("glTF planar water | %ux%u | draws %u | instances %zu | level %.3f\n",
                    targets.planar->extent.width, targets.planar->extent.height, targets.draws,
                    list.transforms.size(), p.water.x);
    return {};
}

// Read the completed opaque scene before the
// transparent tail reattaches colour and depth. Never sample a live attachment.
static Result<> prepareWaterOptics(RasterLesson& app, InstancedScene& scene, Texture* depth,
                                   const Environment* env, Params& p)
{
    auto& targets = scene.waterTargets;
    const auto extent = app.color->extent;
    const bool reflectedClouds = p.waterOptics.x > 0.f && env && env->cloudy() && env->clouds.visible;
    if (!scene.groundShading.planarWater || p.waterOptics.y > 0.f)
    {
        if (!targets.snapshot)
        {
            EX_ASSIGN(targets.snapshot, app.texture(extent, hdr));
            std::printf("glTF water optics | snapshot %ux%u | reflection %.2f | refraction %.2f | clouds %d\n",
                        extent.width, extent.height, p.waterOptics.x, p.waterOptics.y, int(reflectedClouds));
        }
        app.sampleTogether({app.result, depth});
        Inputs inputs{.textures = {app.result, depth}};
        EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
        app.begin({targets.snapshot});
        auto copied = app.fullscreen("BistroWaterSnapshot.frag", inputs);
        app.end();
        if (!copied)
            return copied;
        app.sample(targets.snapshot);
    }

    if (reflectedClouds)
    {
        if (!targets.clouds)
        {
            const VkExtent2D quarter{(extent.width + 3) / 4, (extent.height + 3) / 4};
            EX_ASSIGN(targets.clouds, app.texture(quarter, hdr));
        }
        // Sky is normally added after TAA. Trace the same moving cloud field
        // from the virtual eye below the plane, including off-screen directions.
        Params reflected = p;
        reflected.eye.y = 2.f * p.water.x - p.eye.y;
        reflected.inverseVP = waterMirror(p.water.x) * inverse(p.vp);
        reflected.clouds = env->clouds.parameters();
        reflected.weather = vec4(0.f);
        EX_TRY(drawCloudLayer(app, reflected, env->clouds.noise, targets.clouds));
        p.waterOptics.z = 1.f;
    }
    return {};
}
