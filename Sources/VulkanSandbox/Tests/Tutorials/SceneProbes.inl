// Included by SceneRenderer. Probe captures use the global environment only, so the
// input descriptors never alias the local maps currently being rendered or filtered.
static void bindEnvironment(RasterLesson& app, const Environment& env, bool local)
{
    app.bindings.cube = env.brdf;
    app.bindings.table = {env.diffuse, env.specular, local ? env.probes[0].filtered : env.source,
                          local ? env.probes[1].filtered : env.source};
}

Result<> updateProbes(RasterLesson& app, InstancedScene& scene, const Sun& sun, Environment& env)
{
    env.refreshed = 0;
    if (env.mode == ProbeMode::Global)
        return {};

    const ProbeKey key{&scene, scene.staticRevision, scene.objects.size(), sun.viewProjection, sun.direction,
                       env.intensity, env.rotation(), specularAA, parallaxSettings(), scene.packedLights};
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

    // One static LOD0 instance list for every face. The camera's indirect stream,
    // Hi-Z history and draw statistics are independent of this occasional update.
    _queue.Begin(vec3(0), scene.objects.size());
    for (const auto& object : scene.objects)
    {
        const auto& node = scene.graph[object.node];
        if (!node.worldVisible || scene.materials[object.material].transparent() ||
            (!scene.dynamicNodes.empty() && scene.dynamicNodes[object.node]))
            continue;
        _queue.Submit({.layer = Render::RenderLayer::Opaque, .material = object.material, .mesh = object.mesh,
                       .model = node.world, .dataIndex = uint32_t(object.node)});
    }

    struct Batch
    {
        uint32_t mesh, material, start, count;
    };
    std::vector<Batch> batches;
    std::vector<InstancedScene::Transform> transforms;
    for (const auto group : _queue.Batches())
    {
        const auto start = uint32_t(transforms.size());
        for (const auto& item : group)
            transforms.push_back(scene.transforms[item.dataIndex]);
        batches.push_back({group.front().mesh, group.front().material, start, uint32_t(transforms.size()) - start});
    }
    if (!transforms.empty())
    {
        const auto bytes = transforms.size() * sizeof(InstancedScene::Transform);
        if (!env.stream || env.stream->size() < bytes)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
            if (bytes > props.limits.maxStorageBufferRange)
                return fail(ErrorKind::Unsupported, "Probe instance stream exceeds maxStorageBufferRange");
            EX_ASSIGN(env.stream, app.frameStorage(bytes));
        }
        EX_TRY(env.stream->write(transforms.data(), bytes));
    }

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
    p.shafts = materialSampling(0.f, app.materialAnisotropy); // Probes use native resolution.
    const auto draw = [&](bool depthOnly) -> Result<>
    {
        auto& pass = depthOnly ? shadow : surface;
        pass.params = p;
        app.use(pass);
        app.bindings = {.instances = env.stream};
        if (!depthOnly)
            bindEnvironment(app, env, false);
        const auto planes = depthOnly ? Math::Frustum::ExtractPlanes(p.lightVP, Math::Frustum::NearZO)
                                      : Math::Frustum::ExtractPlanes(p.vp, Math::Frustum::NearNO);
        for (const auto& batch : batches)
        {
            const auto& range = scene.ranges[batch.mesh];
            const auto group = std::span(transforms).subspan(batch.start, batch.count);
            if (std::ranges::none_of(group, [&](const auto& t)
                { return Math::Frustum::Visible(planes, t.world, range.bounds); }))
                continue;
            EX_TRY(bindInstanceMaterial(app, scene.materials[batch.material], env.shadow, depthOnly));
            app.drawIndexedBound(range.count, batch.count, range.first, 0, batch.start);
        }
        return {};
    };

    // Do not bake moving shadows or camera-dependent CSM into the static radiance.
    app.begin({}, env.shadow);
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
            app.begin({env.capture}, env.depth, false, nullptr, face);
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
