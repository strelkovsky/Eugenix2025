// Included by SceneRenderer. Read the completed opaque scene before the
// transparent tail reattaches colour and depth. Never sample a live attachment.
static Result<> prepareWaterOptics(RasterLesson& app, InstancedScene& scene, Texture* depth,
                                   const Environment* env, Params& p)
{
    auto& targets = scene.waterTargets;
    const auto extent = app.color->extent;
    const bool reflectedClouds = p.waterOptics.x > 0.f && env && env->cloudy() && env->clouds.visible;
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

    if (reflectedClouds)
    {
        if (!targets.clouds)
        {
            const VkExtent2D quarter{(extent.width + 3) / 4, (extent.height + 3) / 4};
            EX_ASSIGN(targets.clouds, app.texture(quarter, hdr));
        }
        // Sky is normally added after TAA. Trace the same moving cloud field
        // from the virtual eye below the plane, including off-screen directions.
        mat4 mirror(1.f);
        mirror[1][1] = -1.f;
        mirror[3][1] = 2.f * p.water.x;
        Params reflected = p;
        reflected.eye.y = 2.f * p.water.x - p.eye.y;
        reflected.inverseVP = mirror * inverse(p.vp);
        reflected.clouds = env->clouds.parameters();
        reflected.weather = vec4(0.f);
        EX_TRY(drawCloudLayer(app, reflected, env->clouds.noise, targets.clouds));
        p.waterOptics.z = 1.f;
    }
    return {};
}
