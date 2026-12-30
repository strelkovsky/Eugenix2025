// Included by SceneRenderer. Probe captures use the global environment only, so the
// input descriptors never alias the local maps currently being rendered or filtered.
static void bindEnvironment(RasterLesson& app, const Environment& env, bool local)
{
    app.bindings.cube = env.brdf;
    app.bindings.table = {env.diffuse, env.specular, local ? env.probes[0].filtered : env.source,
                          local ? env.probes[1].filtered : env.source};
}

Status updateProbes(RasterLesson& app, InstancedScene& scene, const Sun& sun, Environment& env)
{
    env.refreshed = 0;
    if (env.mode == ProbeMode::Global)
        return {};

    const ProbeKey key{&scene, scene.staticRevision, scene.objects.size(), sun.viewProjection, sun.direction,
                       env.intensity, env.rotation(), specularAA, parallaxSettings(), scene.packedLights,
                       scene.localShadowWeight(), scene.emission.parameters(), weather.wetness, leaves.settings(),
                       scene.groundShading.parameters(), scene.groundShading.details(), scene.groundShading.climate,
                       scene.groundShading.water};
    for (size_t i = 0; i < env.probes.size(); ++i)
    {
        const auto& box = env.probes[i];
        if (!(box.fade > 0) || !all(lessThan(box.lower, box.origin)) || !all(lessThan(box.origin, box.upper)))
            return fail(ErrorKind::InvalidState, "Reflection probe origin must be inside its box");
        if (env.cached != key || box.origin != box.capturedAt)
            env.refreshed |= 1u << i;
    }
    if (!env.refreshed)
        return {};

    if (!env.capture)
    {
        EX_ASSIGN(env.capture, app.persistentTexture({256, 256}, hdr, 6, 9));
        EX_ASSIGN(env.depth, app.persistentTexture({256, 256}, depthFormat));
        EX_ASSIGN(env.shadow, app.persistentTexture({1024, 1024}, VK_FORMAT_D32_SFLOAT));
        for (auto& probe : env.probes)
            EX_ASSIGN(probe.filtered, app.persistentTexture({256, 256}, hdr, 6, env.specular->levels));
    }

    // A cached probe must never bake shadows cast by moving objects.
    CaptureList list;
    EX_TRY(prepareCaptureList(app, scene, list, env.stream, true));
    EX_TRY(updateLocalShadows(app, scene, &list));

    app.select(scene.mesh);
    surface.program.blend = Blend::Opaque;
    surface.program.depthWrite = true;
    Params p{};
    p.lightVP = sun.viewProjection;
    p.sun = vec4(sun.direction, 0);
    p.shadowFilter.w = 1.f;
    p.positionStep = vec4(1, 1, 1, env.intensity);
    p.probeFrame = env.frame(ProbeMode::Global);
    p.specularAA = float(specularAA);
    p.lamps = scene.packedLights;
    p.ground = scene.groundShading.parameters();
    p.groundDetail = scene.groundShading.details();
    p.water = scene.groundShading.water;
    p.climate = scene.groundShading.climate;
    p.climate.w = std::min(p.climate.w, 1.f); // Keep the diagnostic palette out of probes.
    p.groundDetail.w = 0.f; // Camera fog must not be baked into local reflections.
    p.wind = scene.emission.parameters();
    applyWeather(p, true);
    leaves.apply(p);
    p.localShadow = localShadowParams(scene);
    p.shafts = materialSampling(0.f, app.materialAnisotropy); // Probes use native resolution.
    const auto draw = [&](bool depthOnly) -> Status
    {
        auto& pass = depthOnly ? shadow : surface;
        pass.params = p;
        app.use(pass);
        app.bindings = {.instances = env.stream};
        if (!depthOnly)
        {
            bindEnvironment(app, env, false);
            app.bindings.groundMaps = scene.groundMaps;
            app.bindings.localDepth = (weather.active() || p.localShadow.x > 0.f) ? scene.localShadowAtlas() : env.shadow;
        }
        return drawCaptureList(app, scene, list, p, depthOnly, env.shadow);
    };

    // Do not bake moving shadows or camera-dependent CSM into the static radiance.
    EX_TRY(app.begin({}, env.shadow));
    auto depth = draw(true);
    app.end();
    if (!depth)
        return depth;
    app.sample(env.shadow);

    const auto background = app.background;
    for (size_t i = 0; i < env.probes.size(); ++i)
    {
        if (!(env.refreshed & (1u << i)))
            continue;
        auto& probe = env.probes[i];
        p.eye = probe.origin;
        const auto faces = Math::Cubemap::ViewProjectionsNO(p.eye, .01f, 20.f);
        for (int face = 0; face < 6; ++face)
        {
            app.clearColor(0, 0, 0, 0);
            EX_TRY(app.begin({env.capture}, env.depth, false, nullptr, face));
            app.background = background;
            p.vp = faces[face];
            auto result = draw(false);
            app.end();
            if (!result)
                return result;
        }
        env.capture->finishColorImage(app.cmd);
        EX_TRY(filterEnvironment(app, env.capture, probe.filtered, true));
        probe.capturedAt = probe.origin;
        ++probe.captures;
    }
    env.cached = key;
    return {};
}
