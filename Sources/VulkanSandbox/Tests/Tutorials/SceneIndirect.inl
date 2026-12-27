// The descriptor array is immutable for the lifetime of the uploaded scene.
Result<> prepareBindless(RasterLesson& app, InstancedScene& scene, const VkPhysicalDeviceLimits& limits)
{
    struct alignas(16) Material
    {
        MaterialFactors factors;
        glm::uvec4 maps;
        vec4 lighting;
    };
    static_assert(sizeof(Material) == 96 && offsetof(Material, maps) == 64);

    constexpr uint32_t capacity = 512; // BistroGltf.glsl
    const auto& vk = app._config.vulkan;
    if (!vk.descriptorIndexing || !vk.drawIndirectCount || !vk.features.multiDrawIndirect ||
        app.heaps || app.textureTable.layout || !TextureTable::supported(app._physicalDevice, capacity) ||
        scene.materials.empty() || scene.materials.size() > limits.maxStorageBufferRange / sizeof(Material))
        return {};

    std::vector<Texture*> textures;
    std::vector<Material> materials;
    const auto index = [&](Texture* texture)
    {
        const auto it = std::ranges::find(textures, texture);
        const auto id = uint32_t(it - textures.begin());
        if (it == textures.end())
            textures.push_back(texture);
        return id;
    };

    for (const auto& m : scene.materials)
    {
        if (!m.albedo || !m.normal || !m.properties || !m.emission || !m.occlusion)
            return {};

        // The loader already distinguishes sRGB, linear and sampler addressing in the texture cache.
        auto factors = m.factors;
        factors.flags.w = index(m.occlusion);
        materials.push_back({factors, {index(m.albedo), index(m.normal), index(m.properties), index(m.emission)},
                             materialFlags(m)});
        if (textures.size() > capacity)
            return {};
    }

    EX_ASSIGN(scene.gpu.materialTable, app.storage(materials.size() * sizeof(Material), materials.data()));
    EX_TRY(app.textureTable.init(app._device, app.Renderer::bindings, {VK_SHADER_STAGE_ALL, 0, sizeof(Push)},
                                 app.materialSampler(), textures, capacity, {}, app.sampler));
    scene.bindless = true;
    return {};
}

// Included by SceneRenderer. The CPU caches material/mesh runs, never a camera visibility list.
void buildBatches(InstancedScene& scene)
{
    auto& gpu = scene.gpu;
    gpu.nodes.clear();
    gpu.batches.clear();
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
        gpu.batches.push_back({vec4(range.bounds.center, 1), range.bounds.extents, batch.front().material,
                               {first, uint32_t(gpu.nodes.size()) - first, range.first, range.count}});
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
    scene.stats.bindless = scene.bindless && scene.supportsBindless() && count <= gpu.maxDraws;
    scene.stats.feedback = slot.ready && slot.bindless == scene.stats.bindless;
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
            input[i] = {mat4(1), vec4(0), vec4(0, 0, 0, 1), vec3(0)};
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

    if (scene.stats.bindless)
    {
        if (!gpu.compacted || gpu.compacted->size() < gpu.commands->size())
            EX_ASSIGN(gpu.compacted, app.frameStorage(gpu.commands->size()));
        if (!gpu.counts)
            EX_ASSIGN(gpu.counts, app.frameStorage(2 * sizeof(uint32_t)));

        const Inputs compact{.vertices = gpu.commands, .instances = gpu.compacted, .extra = gpu.counts,
                             .constants = bindings.constants,
                             .storageAccess = {Access::Input, Access::Target, Access::Target},
                             .sync = ComputeSync::IndirectInstances};
        EX_TRY(app.dispatch("BistroGltfCompact.comp", compact, {}, 1, 2));
    }

    // Queue runs describe the cached submission plan, including commands with zero instances.
    ++queue.queues;
    queue.submitted = gpu.submitted;
    queue.ordered = gpu.ordered;

    // The recorded dispatch has not been submitted yet. Only inspect the previous use of this slot.
    if (scene.stats.feedback)
    {
        auto& stats = scene.stats;
        stats.cameraCommands = stats.shadowCommands = count;
        if (stats.bindless)
        {
            std::span<uint32_t> counters;
            EX_ASSIGN(counters, gpu.counts->mapped<uint32_t>());
            stats.shadowCommands = counters[0];
            stats.cameraCommands = counters[1];
            if (stats.shadowCommands > count || stats.cameraCommands > count)
                return fail(ErrorKind::InvalidState, "glTF indirect count exceeds batch capacity");
        }

        auto* commands = stats.bindless ? gpu.compacted : gpu.commands;
        std::span<VkDrawIndexedIndirectCommand> previous;
        EX_ASSIGN(previous, commands->mapped<VkDrawIndexedIndirectCommand>());
        for (const auto& draw : previous.first(stats.shadowCommands))
        {
            stats.shadowCasters += draw.instanceCount;
            app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        }
        for (const auto& draw : previous.subspan(count, stats.cameraCommands))
        {
            stats.visible += draw.instanceCount;
            stats.triangles += draw.instanceCount * (draw.indexCount / 3);
            queue.opaque += draw.instanceCount;
            queue.largestBatch = std::max<size_t>(queue.largestBatch, draw.instanceCount);
            if (draw.instanceCount > 1)
            {
                ++queue.instancedDraws;
                queue.instancedItems += draw.instanceCount;
                queue.potentialDrawSavings += draw.instanceCount - 1;
            }
            app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        }
        if (slot.culling)
        {
            queue.tested += slot.active;
            queue.culled += slot.active - stats.visible;
        }
    }
    else if (!scene.stats.bindless)
        app._stats.draws += 2 * count;
    slot = {true, queue.frustumCulling, scene.stats.bindless, active};
    return {};
}

Result<> drawIndirect(RasterLesson& app, InstancedScene& scene, Texture* shadowMap,
                      SceneDrawStats& stats, bool depthOnly)
{
    auto& gpu = scene.gpu;
    const auto count = scene.stats.commands;
    const auto stride = sizeof(VkDrawIndexedIndirectCommand);
    if (scene.stats.bindless)
    {
        // Keep the ordinary pipeline and bindings intact for CPU-sorted transparent objects.
        auto program = depthOnly ? shadow.program : surface.program;
        program.vertex = depthOnly ? "BistroGltfBindlessShadow.vert" : "BistroGltfBindless.vert";
        program.fragment = depthOnly ? "BistroGltfBindlessShadow.frag" : "BistroGltfBindless.frag";
        program.usesTextureTable = true;
        auto inputs = app.bindings;
        inputs.vertices = gpu.materialTable;
        if (!depthOnly)
            inputs.textures[4] = shadowMap;
        EX_TRY(app.bindDraw(program, inputs));

        const VkDeviceSize view = depthOnly ? 0 : 1;
        app.issueIndirectCount(app.cmd, gpu.compacted->handle(), view * count * stride,
                               gpu.counts->handle(), view * sizeof(uint32_t), count, uint32_t(stride));
        ++app._stats.drawCalls;
        if (depthOnly)
            ++scene.stats.shadowDraws;
        else
            ++stats.draws;
        return {};
    }

    // Material descriptors and push constants are shared by all commands in a run.
    for (uint32_t first = 0; first < count;)
    {
        const auto material = gpu.batches[first].materialIndex;
        uint32_t end = first + 1;
        while (end < count && gpu.batches[end].materialIndex == material && end - first < gpu.maxDraws)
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
