// Shared LOD0 stream for cubemap captures and local light depth projections.
// Independent of the camera frustum, Hi-Z output and indirect draw counters.
struct CaptureList
{
    struct Batch
    {
        uint32_t mesh, material, start, count;
    };
    std::vector<Batch> batches;
    std::vector<InstancedScene::Transform> transforms;
    Buffer* stream{};
};

Result<> prepareCaptureList(RasterLesson& app, const InstancedScene& scene, CaptureList& list,
                            Buffer*& stream, bool staticOnly, const Params* reflected = nullptr)
{
    auto& batches = list.batches;
    auto& transforms = list.transforms;
    _queue.Begin(vec3(0), scene.objects.size());
    for (const auto& object : scene.objects)
    {
        const auto& node = scene.graph[object.node];
        if (!node.worldVisible || scene.materials[object.material].transparent() ||
            (staticOnly && !scene.dynamicNodes.empty() && scene.dynamicNodes[object.node]))
            continue;
        _queue.Submit({.layer = Render::RenderLayer::Opaque, .material = object.material, .mesh = object.mesh,
                       .model = node.world, .dataIndex = uint32_t(object.node)});
    }

    // Reflection captures can contain a large number of grouped trees and
    // grass blades. Compact individual instances before uploading the batches.
    const auto planes = reflected ? std::optional{Math::Frustum::ExtractPlanes(reflected->vp, Math::Frustum::NearNO)}
                                  : std::nullopt;
    for (const auto group : _queue.Batches())
    {
        const auto start = uint32_t(transforms.size());
        for (const auto& item : group)
            scene.appendInstances(transforms, item.dataIndex, item.mesh, item.material);
        if (reflected)
        {
            const auto& range = scene.ranges[group.front().mesh];
            const auto hidden = [&](const auto& t)
            {
                const auto box = scene.padded(range.bounds, t);
                const vec3 up(t.world[0].y, t.world[1].y, t.world[2].y);
                const float side = reflected->waterLight.z > 0.f ? -1.f : 1.f;
                const float center = t.world[3].y + dot(up, box.center);
                const float radius = dot(abs(up), box.extents);
                return (center - reflected->water.x) * side + radius < 0.f ||
                       !Math::Frustum::Visible(*planes, t.world, box);
            };
            transforms.erase(std::remove_if(transforms.begin() + start, transforms.end(), hidden), transforms.end());
            if (start == transforms.size())
                continue;
        }
        batches.push_back({group.front().mesh, group.front().material, start, uint32_t(transforms.size()) - start});
    }
    if (!transforms.empty())
    {
        const auto bytes = transforms.size() * sizeof(InstancedScene::Transform);
        if (!stream || stream->size() < bytes)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
            // Reserve the entire window once so camera movement cannot trigger
            // repeated allocations when another batch becomes visible.
            const auto capacity = reflected ? scene.instanceCount() * sizeof(InstancedScene::Transform) : bytes;
            if (capacity > props.limits.maxStorageBufferRange)
                return fail(ErrorKind::Unsupported, "Capture instance stream exceeds maxStorageBufferRange");
            EX_ASSIGN(stream, app.frameStorage(capacity));
        }
        EX_TRY(stream->write(transforms.data(), bytes));
    }

    list.stream = stream;
    return {};
}

Result<> drawCaptureList(RasterLesson& app, const InstancedScene& scene, const CaptureList& list,
                         const Params& p, bool depthOnly, Texture* sunDepth, uint32_t* drawCount = nullptr)
{
    const auto& batches = list.batches;
    const auto& transforms = list.transforms;
    const auto planes = depthOnly ? Math::Frustum::ExtractPlanes(p.lightVP, Math::Frustum::NearZO)
                                  : Math::Frustum::ExtractPlanes(p.vp, Math::Frustum::NearNO);
    for (const auto& batch : batches)
    {
        const auto& range = scene.ranges[batch.mesh];
        const auto group = std::span(transforms).subspan(batch.start, batch.count);
        if (std::ranges::none_of(group, [&](const auto& t)
            { return Math::Frustum::Visible(planes, t.world, scene.padded(range.bounds, t)); }))
            continue;
        EX_TRY(bindInstanceMaterial(app, scene.materials[batch.material], sunDepth, depthOnly));
        if (drawCount)
            ++*drawCount;
        app.drawIndexedBound(range.count, batch.count, range.first, 0, batch.start);
    }
    return {};
}

static constexpr uint32_t localTile = 512;
static constexpr float localNear = .01f;
static constexpr float localGuard = 1.f - 4.f / localTile;

static vec4 localShadowParams(const InstancedScene& scene)
{
    return {scene.localShadowWeight(), localNear, float(localTile), localGuard};
}

// Rows follow the compacted light array. A spot occupies column zero, a
// point occupies six columns in Math::Cubemap::Faces order. The viewport
// has positive height, matching the UV axes in BistroLocalShadows.glsl.
Result<> updateLocalShadows(RasterLesson& app, InstancedScene& scene, const CaptureList* probe = nullptr)
{
    const bool lamps = scene.localShadowWeight() > 0.f;
    const bool shelter = weather.active();
    if (!lamps && !shelter)
        return {};

    auto& cache = scene.localMaps;
    const auto& lights = scene.packedLights;
    const bool staticOnly = probe && std::ranges::any_of(scene.dynamicNodes, [](auto v) { return v != 0; });
    // Colour, intensity, inner cone and filter strength don't affect depth.
    decltype(cache.projections) projections{};
    uint32_t faces = 0;
    for (size_t i = 0; lamps && i < scene.maxLights && lights[3 * i].w > 0.f; ++i)
    {
        projections[2 * i] = lights[3 * i];
        projections[2 * i + 1] = lights[3 * i + 2];
        if (lights[3 * i].w > localNear)
            faces += lights[3 * i + 2].w < 0.f ? 6 : 1;
    }
    auto& target = cache.targets[lamps ? (shelter ? 2 : 0) : 1];
    const bool hit = cache.ready && cache.atlas == target && cache.staticOnly == staticOnly &&
                     cache.projections == projections &&
                     cache.objects == scene.objects.size();
    if (!probe)
    {
        scene.stats.localFaces = faces;
        scene.stats.localReused = hit;
    }
    if (hit)
        return {};

    // Lamp PCF addresses tiles in texels. Append the shelter projection
    // below those rows without changing any local light coordinates.
    const uint32_t rows = lamps ? uint32_t(InstancedScene::maxLights) * localTile : 0;
    if (!target)
    {
        const VkExtent2D extent{lamps ? 6 * localTile : shelterTile, rows + (shelter ? shelterTile : 0)};
        EX_ASSIGN(target, app.persistentTexture(extent, VK_FORMAT_D32_SFLOAT));
    }
    cache.atlas = target;
    cache.ready = false;

    // Reuse the probe's static list while capturing. Use separate backing
    // storage for the camera, so adding dynamic casters cannot overwrite it.
    CaptureList camera;
    if (!probe)
        EX_TRY(prepareCaptureList(app, scene, camera, cache.stream, false));
    const auto& list = probe ? *probe : camera;
    app.select(scene.mesh);
    app.bindings = {.instances = list.stream};
    app.begin({}, cache.atlas);
    Result<> result{};
    if (shelter)
    {
        const VkRect2D rect{{0, int32_t(rows)}, {shelterTile, shelterTile}};
        const VkViewport viewport{0, float(rows), float(shelterTile), float(shelterTile), 0, 1};
        vkCmdSetViewport(app.cmd, 0, 1, &viewport);
        vkCmdSetScissor(app.cmd, 0, 1, &rect);
        Params p{};
        p.positionStep = scene.windTimes();
        p.lightVP = rainProjection();
        shadow.params = p;
        app.use(shadow);
        result = drawCaptureList(app, scene, list, p, true, nullptr);
    }
    for (uint32_t i = 0; lamps && result && i < scene.maxLights; ++i)
    {
        const auto source = lights[3 * i];
        if (source.w <= localNear)
            continue;
        const vec3 origin(source);
        const auto cone = lights[3 * i + 2];
        const bool point = cone.w < 0.f;
        const float halfAngle = point ? radians(45.f) : std::acos(std::min(cone.w, .99999994f));
        mat4 remap(1.f);
        remap[0][0] = remap[1][1] = localGuard;
        remap[2][2] = remap[3][2] = .5f;
        const auto projection = remap * Math::PerspectiveNO(2.f * halfAngle, 1.f, localNear, source.w);
        for (uint32_t face = 0; result && face < (point ? 6u : 1u); ++face)
        {
            const auto& axis = Math::Cubemap::Faces[face];
            const vec3 direction = point ? axis.forward : vec3(cone);
            const vec3 up = point ? axis.up : std::abs(cone.y) < .99f ? vec3(0, 1, 0) : vec3(0, 0, 1);
            Params p{};
            p.positionStep = scene.windTimes();
            p.lightVP = projection * lookAtRH(origin, origin + direction, up);
            const VkRect2D rect{{int32_t(face * localTile), int32_t(i * localTile)}, {localTile, localTile}};
            const VkViewport viewport{float(rect.offset.x), float(rect.offset.y), float(localTile), float(localTile), 0, 1};
            vkCmdSetViewport(app.cmd, 0, 1, &viewport);
            vkCmdSetScissor(app.cmd, 0, 1, &rect);
            shadow.params = p;
            app.use(shadow);
            result = drawCaptureList(app, scene, list, p, true, nullptr, probe ? nullptr : &scene.stats.localDraws);
        }
    }
    app.end();
    if (!result)
        return result;
    app.sample(cache.atlas);
    cache.projections = projections;
    cache.objects = scene.objects.size();
    cache.staticOnly = staticOnly;
    cache.ready = true;
    ++cache.builds;
    return {};
}
