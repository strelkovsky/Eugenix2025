// Included by SceneRenderer. The CPU caches material/mesh runs, never a camera visibility list.
void buildBatches(InstancedScene& scene)
{
    auto& gpu = scene.gpu;
    gpu.nodes.clear();
    gpu.batches.clear();
    gpu.materials.clear();
    gpu.transparent.clear();
    gpu.completed = {};
    gpu.objectCount = scene.objects.size();

    _queue.Begin({}, scene.objects.size(), Render::QueueSubmission::MultiDraw);
    for (const auto& object : scene.objects)
    {
        if (scene.materials[object.material].transparent())
            gpu.transparent.push_back(object);
        else
            _queue.Submit({.material = object.material, .mesh = object.mesh, .dataIndex = uint32_t(object.node)});
    }

    Render::RenderQueueStats plan;
    for (const auto batch : _queue.Batches(plan))
    {
        const auto first = uint32_t(gpu.nodes.size());
        for (const auto& item : batch)
            gpu.nodes.push_back(item.dataIndex);

        const auto& range = scene.ranges[batch.front().mesh];
        gpu.batches.push_back({vec4(range.bounds.center, 1), vec4(range.bounds.extents, 0),
                               {first, uint32_t(gpu.nodes.size()) - first, range.first, range.count}});
        gpu.materials.push_back(batch.front().material);
    }
    gpu.submitted = plan.submitted;
    gpu.ordered = plan.ordered;
}

Result<> cullInstances(RasterLesson& app, InstancedScene& scene, const SceneView& view, const Sun& sun)
{
    using Batch = InstancedScene::Batch;
    using Transform = InstancedScene::Transform;
    auto& gpu = scene.gpu;
    auto& queue = app._stats.queue;
    if (!scene.gpuCulling || !gpu.maxGroups || !queue.sortOpaque || !queue.autoInstance || app._queueDebug.enabled)
    {
        gpu.completed = {};
        return {};
    }

    if (gpu.objectCount != scene.objects.size())
        buildBatches(scene);
    if (gpu.batches.empty() || gpu.batches.size() > gpu.maxGroups)
        return {};

    const uint32_t count = uint32_t(gpu.batches.size());
    const uint32_t candidates = uint32_t(gpu.nodes.size());
    if (!gpu.input || gpu.input->size() < candidates * sizeof(Transform))
        EX_ASSIGN(gpu.input, app.frameStorage(candidates * sizeof(Transform)));
    if (!gpu.commands || gpu.groups->size() < count * sizeof(Batch))
    {
        EX_ASSIGN(gpu.groups, app.frameStorage(count * sizeof(Batch)));
        EX_ASSIGN(gpu.commands, app.frameStorage(2 * count * sizeof(VkDrawIndexedIndirectCommand)));
    }

    // Frame storage rotates after submission. This slot's fence has signalled before render().
    auto& slot = gpu.completed[app._frameIndex];
    scene.stats.indirect = true;
    scene.stats.feedback = slot.ready;
    scene.stats.commands = count;
    if (!slot.ready)
        EX_TRY(gpu.groups->write(gpu.batches.data(), count * sizeof(Batch)));

    std::span<Transform> input;
    EX_ASSIGN(input, gpu.input->mapped<Transform>());
    uint32_t active = 0;
    for (uint32_t i = 0; i < candidates; ++i)
    {
        const auto node = gpu.nodes[i];
        if (scene.graph[node].worldVisible)
        {
            input[i] = scene.transforms[node];
            ++active;
        }
        else
            input[i] = {mat4(1), vec4(0), vec4(0, 0, 0, 1), vec4(0)};
    }

    struct alignas(16) Cull
    {
        Math::Frustum::Planes shadow, camera;
        glm::uvec4 config;
    };
    static_assert(sizeof(Cull) == 208);
    const Cull params{Math::Frustum::ExtractPlanes(sun.viewProjection, Math::Frustum::NearZO),
                      queue.frustumCulling ? Math::Frustum::ExtractPlanes(view.stableVP, Math::Frustum::NearNO)
                                           : Math::Frustum::Planes{},
                      {candidates, count, 0, 0}};
    using Access = PassInspector::Access;
    Inputs bindings{.vertices = gpu.input, .instances = gpu.groups, .extra = scene.stream,
                    .auxiliary = gpu.commands,
                    .storageAccess = {Access::Input, Access::Input, Access::Target, Access::Target},
                    .sync = ComputeSync::IndirectInstances};
    EX_ASSIGN(bindings.constants, app.writeUniforms(&params, sizeof(params)));
    EX_TRY(app.dispatch("BistroGltfCull.comp", bindings, {}, count, 2));

    // Queue runs describe the cached submission plan, including commands with zero instances.
    ++queue.queues;
    queue.submitted = gpu.submitted;
    queue.ordered = gpu.ordered;

    // The recorded dispatch has not been submitted yet. Only inspect the previous use of this slot.
    if (slot.ready)
    {
        std::span<VkDrawIndexedIndirectCommand> previous;
        EX_ASSIGN(previous, gpu.commands->mapped<VkDrawIndexedIndirectCommand>());
        if (slot.culling)
            queue.tested += slot.active;
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto& shadowDraw = previous[i];
            const auto& draw = previous[count + i];
            scene.stats.shadowCasters += shadowDraw.instanceCount;
            scene.stats.visible += draw.instanceCount;
            scene.stats.triangles += draw.instanceCount * (draw.indexCount / 3);
            queue.opaque += draw.instanceCount;
            queue.largestBatch = std::max<size_t>(queue.largestBatch, draw.instanceCount);
            if (draw.instanceCount > 1)
            {
                ++queue.instancedDraws;
                queue.instancedItems += draw.instanceCount;
                queue.potentialDrawSavings += draw.instanceCount - 1;
            }
            app._stats.geometry(shadowDraw.indexCount, shadowDraw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
            app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        }
        if (slot.culling)
            queue.culled += slot.active - scene.stats.visible;
    }
    else
        app._stats.draws += 2 * count;
    slot = {true, queue.frustumCulling, active};
    return {};
}

Result<> drawIndirect(RasterLesson& app, InstancedScene& scene, Texture* shadowMap,
                      SceneDrawStats& stats, bool depthOnly)
{
    auto& gpu = scene.gpu;
    const auto count = scene.stats.commands;
    const auto stride = sizeof(VkDrawIndexedIndirectCommand);
    // Material descriptors and push constants are shared by all commands in a run.
    for (uint32_t first = 0; first < count;)
    {
        const auto material = gpu.materials[first];
        uint32_t end = first + 1;
        while (end < count && gpu.materials[end] == material && end - first < gpu.maxDraws)
            ++end;

        EX_TRY(bindInstanceMaterial(app, scene.materials[material], shadowMap, depthOnly));
        const auto offset = (depthOnly ? first : count + first) * stride;
        app.issueIndirect(app.cmd, gpu.commands->handle(), offset, end - first, uint32_t(stride));
        ++app._stats.drawCalls;
        if (depthOnly)
            ++scene.stats.shadowDraws;
        else
            ++stats.draws;
        first = end;
    }
    return {};
}
