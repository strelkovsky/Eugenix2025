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
        app.heaps || app.textureTable.layout || !TextureTable::supported(app._physicalDevice, capacity, app.localShadowBinding) ||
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
    gpu.candidates.clear();
    gpu.batches.clear();
    gpu.hasLods = false;
    gpu.groundNodes.clear();
    gpu.transparent.clear();
    scene.resetHistory();
    gpu.objectCount = scene.objects.size();

    _queue.Begin({}, scene.objects.size(), Render::QueueSubmission::MultiDraw);
    uint32_t groundMaterial{};
    for (const auto& object : scene.objects)
    {
        if (object.mesh == scene.grass.mesh)
            continue;
        if (scene.isGround(object.mesh))
        {
            if ((object.mesh - scene.groundMesh) % HeightField::chunkCount == 0)
            {
                groundMaterial = object.material;
                gpu.groundNodes.push_back(object.node);
            }
            continue;
        }
        if (scene.materials[object.material].transparent())
            gpu.transparent.push_back(object);
        else
            _queue.Submit({.material = object.material, .mesh = object.mesh, .dataIndex = uint32_t(object.node)});
    }

    const auto addBatch = [&](uint32_t mesh, uint32_t material, uint32_t first, uint32_t count)
    {
        const auto& range = scene.ranges[mesh];
        const auto& [one, two] = range.lods;
        gpu.hasLods |= one.count != 0;
        // A non-terrain batch can use the unused morph count for an atlas material.
        const float auxiliary = range.impostorMaterial == UINT32_MAX ? float(range.morphIndices) :
                                -float(range.impostorMaterial + 1);
        gpu.batches.push_back({vec4(range.bounds.center, 1), range.bounds.extents, material,
                               {first, count, range.first, range.count},
                               {one.first, one.count, two.first, two.count},
                               {one.error, two.error, scene.isGround(mesh) ? 1.f : 0.f, auxiliary}});
    };

    // A dense prefix indexed by (chunk, terrain node) lets scatter locate its
    // parent's LOD even after sorting, grid replication or temporal compaction.
    if (!scene.pages.empty())
    {
        // Streamed pages have independent vertex ranges, bounds and LOD errors.
        for (const auto& object : scene.objects)
            if (scene.isGround(object.mesh))
            {
                addBatch(object.mesh, object.material, uint32_t(gpu.candidates.size()), 1);
                gpu.candidates.push_back(object);
            }
    }
    else if (!gpu.groundNodes.empty())
    {
        for (uint32_t i = 0; i < HeightField::chunkCount; ++i)
        {
            const auto start = uint32_t(gpu.candidates.size());
            for (auto node : gpu.groundNodes)
                gpu.candidates.push_back({node, scene.groundMesh + i, groundMaterial});
            addBatch(scene.groundMesh + i, groundMaterial, start, uint32_t(gpu.groundNodes.size()));
        }
    }
    gpu.groundBatches = uint32_t(gpu.batches.size());

    Render::RenderQueueStats plan;
    for (const auto batch : _queue.Batches(plan))
    {
        const auto first = uint32_t(gpu.candidates.size());
        for (const auto& item : batch)
            gpu.candidates.push_back({item.dataIndex, item.mesh, item.material});
        addBatch(batch.front().mesh, batch.front().material, first, uint32_t(gpu.candidates.size()) - first);
    }

    // Each cull workgroup handles two waves of 64 candidates, including a partial tail.
    gpu.candidateCount = gpu.candidates.size();
    gpu.firstGrassBatch = uint32_t(gpu.batches.size());
    const auto& grass = scene.grass;
    for (size_t patch = 0; patch < scene.grassNodes.size(); ++patch)
        for (uint32_t i = 0; i < grass.count(); i += 128)
        {
            const auto count = std::min(128u, grass.count() - i);
            addBatch(grass.mesh, grass.material, uint32_t(gpu.candidateCount), count);
            gpu.candidateCount += count;
        }
    gpu.submitted = plan.submitted;
    gpu.ordered = plan.ordered;
}

// Hi-Z rejects against the farthest surface. SSR walks the nearest depth of the final camera pass.
static Result<> allocatePyramid(RasterLesson& app, Texture*& pyramid, bool reflections)
{
    const auto size = app.color->extent;
    const VkExtent2D half{(size.width + 1) / 2, (size.height + 1) / 2};
    const uint32_t levels = std::bit_width(std::max(half.width, half.height));
    pyramid = &app.images.emplace_back();
    EX_TRY(pyramid->init(app._device, app._deviceMemoryProperties, half, VK_FORMAT_R32_SFLOAT,
                         1, VK_SAMPLE_COUNT_1_BIT, reflections ? std::min(7u, levels) : levels,
                         app.imageBarriers, VK_IMAGE_USAGE_STORAGE_BIT));
    pyramid->nearest = true;
    return {};
}

static Result<> buildDepthPyramid(RasterLesson& app, Texture* depth, Texture* pyramid, bool reflections)
{
    app.sample(depth);
    pyramid->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
    for (uint32_t level = 0; level < pyramid->levels; ++level)
    {
        Inputs reduce{.textures = {level ? pyramid : depth}, .output = pyramid, .outputLevel = level,
                      .inputMip = level ? level - 1 : VK_REMAINING_MIP_LEVELS, .sync = ComputeSync::SampleNextMip};
        const auto width = std::max(1u, pyramid->extent.width >> level);
        const auto height = std::max(1u, pyramid->extent.height >> level);
        EX_TRY(app.dispatch(reflections ? "BistroSSRDepth.comp" : "BistroReduce.comp", reduce, {},
                            (width + 7) / 8, (height + 7) / 8));
    }
    app.sample(pyramid);

    return {};
}

// Camera-only depth. The material table and alpha test are identical to the shadow pass.
Result<> filterOccluded(RasterLesson& app, InstancedScene& scene, const mat4& rasterVP, vec3 eye,
                        const DynamicUniformSlice& constants)
{
    auto& gpu = scene.gpu;
    const auto bytes = scene.stats.cameraSlices() * gpu.candidateCount * sizeof(InstancedScene::Transform);
    if (!gpu.filtered || gpu.filtered->size() < bytes)
        EX_ASSIGN(gpu.filtered, app.frameStorage(bytes));

    const auto count = scene.stats.commands;
    constexpr uint32_t stride = sizeof(VkDrawIndexedIndirectCommand);
    app.select(scene.mesh);
    app.begin({}, scene.occlusion.depth);
    cameraDepth.params.vp = rasterVP;
    cameraDepth.params.eye = eye;
    cameraDepth.params.positionStep = scene.windTimes();
    cameraDepth.program.usesTextureTable = true;
    app.use(cameraDepth);
    Inputs inputs{.vertices = gpu.materialTable, .instances = scene.stream};
    auto bound = app.bindDraw(cameraDepth.program, inputs);
    if (bound)
    {
        // The middle slice contains the current frustum survivors, including empty LOD slots.
        app.issueIndirect(app.cmd, gpu.commands->handle(), VkDeviceSize(count) * stride, count, stride);
        ++app._stats.drawCalls;
    }
    app.end();
    if (!bound)
        return bound;
    EX_TRY(buildDepthPyramid(app, scene.occlusion.depth, scene.occlusion.pyramid, false));

    // Reuse the command allocation with a disjoint output slice. Publish both prior accesses
    // because set 0 exposes the entire allocation to the shader.
    app.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    using Access = PassInspector::Access;
    const Inputs filter{.vertices = scene.stream, .instances = gpu.groups, .extra = gpu.filtered,
                        .auxiliary = gpu.commands, .textures = {scene.occlusion.pyramid}, .constants = constants,
                        .storageAccess = {Access::Input, Access::Input, Access::Target, Access::ReadWrite},
                        .sync = ComputeSync::IndirectInstances};
    return app.dispatch("BistroGltfOcclusion.comp", filter, {}, count);
}

Result<> compactCommands(RasterLesson& app, const auto& gpu, const Push& pass, uint32_t views)
{
    using Access = PassInspector::Access;
    const Inputs compact{.vertices = gpu.commands, .instances = gpu.compacted, .extra = gpu.counts,
                         .constants = gpu.constants,
                         .storageAccess = {Access::Input, Access::Target, Access::Target},
                         .sync = ComputeSync::IndirectInstances};
    return app.dispatch("BistroGltfCompact.comp", compact, pass, 1, views);
}

Result<> cullLate(RasterLesson& app, InstancedScene& scene)
{
    using Access = PassInspector::Access;
    auto& gpu = scene.gpu;
    EX_TRY(buildDepthPyramid(app, scene.occlusion.depth, scene.occlusion.pyramid, false));

    // The entire stream and command allocations are bound in both passes. Finish early reads
    // before appending late instances, replacing history and compacting the third command list.
    app.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT |
                    VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    const Push pass{.mode = {2, !gpu.historyValid, int(scene.showGroundLod), 0}};
    const Inputs late{.vertices = scene.stream, .instances = gpu.groups, .extra = gpu.history,
                      .auxiliary = gpu.commands, .textures = {scene.occlusion.pyramid}, .constants = gpu.constants,
                      .storageAccess = {Access::ReadWrite, Access::Input, Access::ReadWrite, Access::Target},
                      .sync = ComputeSync::IndirectInstances};
    EX_TRY(app.dispatch("BistroGltfLate.comp", late, pass, uint32_t(gpu.batches.size())));
    EX_TRY(compactCommands(app, scene.gpu, pass, 1));
    gpu.historyValid = true;
    return {};
}

// Convert shadow texels to world units once per frame. Perspective lights need a depth-dependent metric.
static float shadowLodLimit(const Sun& sun, const InstancedScene::ShadowTile& tile)
{
    const auto extent = tile.rect.extent;
    if (!(sun.lodTexels > 0) || !std::isfinite(sun.lodTexels) || !extent.width || !extent.height)
        return 0.f;

    const auto rows = transpose(tile.projection);
    if (vec3(rows[3]) != vec3(0) || !(rows[3].w > 0))
        return 0.f;

    // Largest singular value of the 2x3 world-to-texel map, including non-square maps.
    const auto x = vec3(rows[0]) * (.5f * extent.width / rows[3].w);
    const auto y = vec3(rows[1]) * (.5f * extent.height / rows[3].w);
    const float xx = dot(x, x), yy = dot(y, y);
    const float density = std::sqrt(.5f * (xx + yy + std::hypot(xx - yy, 2.f * dot(x, y))));
    return density > 0 && std::isfinite(density) ? sun.lodTexels / density : 0.f;
}

void prepareCulling(RasterLesson& app, InstancedScene& scene, const SceneView& view, const Sun& sun)
{
    auto& gpu = scene.gpu;
    const auto& queue = app._stats.queue;
    if (scene.gpuCulling && gpu.maxGroups && queue.sortOpaque && queue.autoInstance && !app._queueDebug.enabled)
    {
        if (gpu.objectCount != scene.objects.size())
            buildBatches(scene);
        scene.stats.indirect = !gpu.batches.empty() && gpu.batches.size() <= gpu.maxGroups;
    }
    if (!scene.stats.indirect)
    {
        scene.resetHistory();
        return;
    }

    auto& stats = scene.stats;
    const auto capacity = gpu.maxStorageRange / sizeof(InstancedScene::Transform);
    const auto groups = uint32_t(gpu.batches.size());
    stats.bindless = scene.bindless && scene.supportsBindless() && groups <= gpu.maxDraws;
    stats.hiZ = stats.bindless && scene.hiZ && scene.supportsHiZ() && queue.frustumCulling;
    if ((stats.tileCount + 1) * gpu.candidateCount + gpu.transparent.size() > capacity)
    {
        stats.indirect = stats.bindless = stats.hiZ = false;
        scene.resetHistory();
        return;
    }
    stats.temporal = stats.hiZ && scene.temporalHiZ &&
                     (stats.tileCount + 3) * gpu.candidateCount + gpu.transparent.size() <= capacity;

    // Camera and shadow share command capacity, but reserve transform slices independently.
    // Preserve the camera path first if the device cannot fit both sets of LODs.
    if (gpu.hasLods && (!stats.bindless || groups <= gpu.maxDraws / 3) &&
        (!stats.hiZ || stats.temporal || groups <= gpu.maxGroups / 3))
    {
        const auto fits = [&]
        {
            return stats.streamSlices() * gpu.candidateCount + gpu.transparent.size() <= capacity;
        };
        if (view.pixelBudget > 0 && view.focalPixels > 0)
        {
            stats.cameraTolerance = view.pixelBudget / view.focalPixels;
            if (!std::isfinite(stats.cameraTolerance) || !fits())
                stats.cameraTolerance = 0.f;
        }
        stats.shadowLimit = shadowLodLimit(sun, stats.tiles[0]);
        if (!std::isfinite(stats.shadowLimit) || !fits())
            stats.shadowLimit = 0.f;
        if (stats.shadowLimit > 0)
            for (uint32_t i = 0; i < stats.tileCount; ++i)
                stats.tiles[i].limit = shadowLodLimit(sun, stats.tiles[i]);
    }
    stats.commands = groups * stats.lodStride();
    stats.smoothLod = stats.cameraTolerance > 0 && scene.transitions.enabled;
}

struct alignas(16) Cull
{
    std::array<Math::Frustum::Planes, 3> shadows;
    Math::Frustum::Planes camera;
    glm::uvec4 config;
    mat4 cameraVP;
    vec4 eyeLod;
    float hysteresis, fadeStep;
    uint32_t fadeBase, resetLod;
    vec4 limits; // XYZ world-space tolerances, W number of shadow tiles.
    std::array<glm::uvec4, 7> jobs; // Camera and up to three dynamic/static pairs.
    float impostorRatio{};
    uint32_t forestTree{};
};
static_assert(sizeof(Cull) == 640 && offsetof(Cull, limits) == 496);

template<class Root>
Result<> scatterGrass(RasterLesson& app, InstancedScene& scene, Buffer* sourceTransforms,
                      uint32_t sourceBase, Root rootFor)
{
    using Access = PassInspector::Access;
    auto& gpu = scene.gpu;
    const auto& grass = scene.grass;
    auto scatterOffset = sourceBase + uint32_t(gpu.candidates.size());
    for (auto node : scene.grassNodes)
    {
        const auto root = rootFor(node);
        Inputs scatter{.vertices = sourceTransforms, .instances = gpu.terrainPlanes,
                       .storageAccess = {grass.terrain ? Access::ReadWrite : Access::Target, Access::Input},
                       .sync = ComputeSync::Global};
        EX_ASSIGN(scatter.constants, app.writeUniforms(&root, sizeof(root)));
        Push args{.color = {HeightField::extent, HeightField::scale, float(HeightField::cells), grass.slopeLimit()},
                  .params = {grass.cellSize(), grass.height, 0},
                  .mode = {int(scatterOffset), int(grass.columns), int(grass.rows), int(grass.seed)}};
        if (grass.terrain)
        {
            const auto parent = scene.graph[node].parent;
            const auto it = std::ranges::find(gpu.groundNodes, parent.value_or(SIZE_MAX));
            if (it == gpu.groundNodes.end())
                return fail(ErrorKind::InvalidState, "Terrain grass has no ground node");
            const auto page = uint32_t(it - gpu.groundNodes.begin());
            const bool streamed = !scene.pages.empty();
            if (streamed)
                scatter.instances = scene.pages[page].planes;
            const glm::uvec4 layout{sourceBase + (streamed ? page * HeightField::chunkCount : page),
                                    streamed ? 1u : uint32_t(gpu.groundNodes.size()),
                                    HeightField::chunkSide, HeightField::finePlanes};
            args.model[0] = std::bit_cast<vec4>(layout);
        }
        const auto shader = grass.terrain ? "BistroGltfTerrainGrass.comp" : "BistroGltfGrass.comp";
        EX_TRY(app.dispatch(shader, scatter, args, (grass.count() + 63) / 64));
        scatterOffset += grass.count();
    }
    return {};
}

Result<> cullInstances(RasterLesson& app, InstancedScene& scene, const SceneView& view, const mat4& rasterVP)
{
    using Batch = InstancedScene::Batch;
    using Transform = InstancedScene::Transform;
    auto& gpu = scene.gpu;
    auto& queue = app._stats.queue;
    const auto count = scene.stats.commands;
    const auto groups = uint32_t(gpu.batches.size());
    const auto candidates = uint32_t(gpu.candidateCount);
    const bool temporal = scene.stats.temporal;
    if (!temporal || app._cameraCut)
        gpu.historyValid = false;
    if (!scene.stats.smoothLod || app._cameraCut)
        gpu.lodValid = false;
    if (scene.stats.hiZ && !scene.occlusion.pyramid)
    {
        EX_ASSIGN(scene.occlusion.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
        EX_TRY(allocatePyramid(app, scene.occlusion.pyramid, false));
    }
    if (temporal && (!gpu.history || gpu.history->size() < candidates * sizeof(uint32_t)))
    {
        EX_ASSIGN(gpu.history, app.storage(candidates * sizeof(uint32_t)));
        gpu.historyValid = false;
    }
    if (!temporal && (!gpu.input || gpu.input->size() < candidates * sizeof(Transform)))
        EX_ASSIGN(gpu.input, app.frameStorage(candidates * sizeof(Transform)));
    if (!gpu.groups || gpu.groups->size() < groups * sizeof(Batch))
        EX_ASSIGN(gpu.groups, app.frameStorage(groups * sizeof(Batch)));

    // Temporal rendering keeps separate shadow, early and late lists plus a frustum count per batch.
    const auto staticView = scene.stats.staticView();
    const auto& state = scene.stats;
    const auto slices = state.viewCount() + (state.split ? state.tileCount : 0u);
    // Append one outgoing count per LOD command for each camera pass. These slots are never drawn.
    const auto fadeBase = scene.stats.smoothLod ? slices * count : 0u;
    const auto extras = scene.stats.smoothLod ? (scene.stats.hiZ ? 2u : 1u) : 0u;
    const auto commandBytes = (slices + extras) * count * sizeof(VkDrawIndexedIndirectCommand);
    if (!gpu.commands || gpu.commands->size() < commandBytes)
    {
        EX_ASSIGN(gpu.commands, app.frameStorage(commandBytes));
        gpu.completed = {};
    }

    // Frame storage rotates after submission. This slot's fence has signalled before render().
    auto& slot = gpu.completed[app._frameIndex];
    scene.stats.feedback = slot.ready && slot.bindless == scene.stats.bindless && slot.hiZ == scene.stats.hiZ &&
                           slot.temporal == temporal && slot.cameraSlices == scene.stats.cameraSlices() &&
                           slot.shadowSlices == scene.stats.shadowSlices() &&
                           slot.fadeBase == fadeBase && slot.staticView == staticView &&
                           slot.tileCount == state.tileCount;
    scene.stats.seeded = scene.stats.feedback && slot.seeded;
    scene.stats.shadowFeedback = state.feedback && slot.shadowMask == state.shadowMask &&
                                 slot.staticMask == state.staticMask;
    if (!slot.ready)
        EX_TRY(gpu.groups->write(gpu.batches.data(), groups * sizeof(Batch)));

    std::span<Transform> input;
    EX_ASSIGN(input, (temporal ? scene.stream : gpu.input)->mapped<Transform>());
    if (temporal)
        input = input.subspan(scene.streamTail() - candidates, candidates);
    uint32_t active = 0;
    const auto candidate = [&](size_t node, uint32_t mesh, uint32_t material, uint32_t size) -> Transform
    {
        if (!scene.graph[node].worldVisible)
            return {mat4(1), vec4(0), vec4(0, 0, 0, 1), vec3(0)};

        auto t = scene.instance(node, mesh, material);
        // Preserve the dynamic bit across scatter and camera LOD selection.
        if (staticView && scene.dynamicNodes[node])
            t.materialIndex = 0x80000000u;
        active += size;
        return t;
    };
    for (size_t i = 0; i < gpu.candidates.size(); ++i)
    {
        const auto& [node, mesh, material] = gpu.candidates[i];
        input[i] = candidate(node, mesh, material, 1);
    }

    const bool plantLod = scene.grass.terrain && state.cameraTolerance > 0;
    if (state.smoothLod || plantLod)
    {
        constexpr auto stride = 3 * sizeof(uint32_t); // std430 Transition, two uints and a float.
        if (!gpu.lodHistory || gpu.lodHistory->size() < candidates * stride)
        {
            EX_ASSIGN(gpu.lodHistory, app.storage(candidates * stride));
            gpu.lodValid = false;
        }
    }
    const float duration = scene.transitions.durationMs * .001f;
    const float step = duration > 0 ? std::clamp(app.delta / duration, 0.f, 1.f) : 1.f;
    Cull params{{}, queue.frustumCulling ? Math::Frustum::ExtractPlanes(view.stableVP, Math::Frustum::NearNO)
                                         : Math::Frustum::Planes{},
                {candidates, count, state.hiZ ? app.color->extent.width : 0u, state.hiZ ? app.color->extent.height : 0u},
                rasterVP, {view.eye, state.cameraTolerance},
                std::clamp(scene.transitions.hysteresis, 0.f, .5f), step, fadeBase, !gpu.lodValid};
    // Keep list offsets fixed even when only a subset of the atlas needs updating.
    params.limits.w = float(state.tileCount);
    if (view.focalPixels > 0.f)
        params.impostorRatio = scene.impostorPixels / view.focalPixels;
    params.forestTree = scene.forestTree;
    params.jobs[0] = {1, 1, 0, 0};
    uint32_t viewsToCull = 1;
    for (uint32_t i = 0; i < state.tileCount; ++i)
    {
        params.limits[i] = state.tiles[i].limit;
        if (!(state.shadowMask & (1u << i)))
            continue;
        params.shadows[i] = Math::Frustum::ExtractPlanes(state.tiles[i].projection, Math::Frustum::NearZO);
        params.jobs[viewsToCull++] = {state.shadowView(i, false), 0, i, 0};
        if (state.staticMask & (1u << i))
            params.jobs[viewsToCull++] = {state.shadowView(i, true), 0, i, 1};
    }
    using Access = PassInspector::Access;
    EX_ASSIGN(gpu.constants, app.writeUniforms(&params, sizeof(params)));
    static_assert(offsetof(Push, mode) == 96); // BistroGltfCommands.glsl
    const Push pass{.mode = {int(temporal), !gpu.historyValid, int(scene.showGroundLod), int(state.split)}};
    auto* sourceTransforms = temporal ? scene.stream : gpu.input;
    const auto& grass = scene.grass;
    const auto selectLevels = [&](uint32_t first, uint32_t size) -> Result<>
    {
        const Inputs lod{.vertices = sourceTransforms, .instances = gpu.groups, .extra = gpu.lodHistory,
                         .constants = gpu.constants,
                         .storageAccess = {Access::ReadWrite, Access::Input, Access::ReadWrite},
                         .sync = ComputeSync::Global};
        auto selection = pass;
        selection.mode.z = int(first);
        return app.dispatch("BistroGltfLod.comp", lod, selection, size);
    };
    // Update the ground once, before any tuft reads its parent's level.
    const auto preselected = plantLod ? gpu.groundBatches : 0u;
    if (preselected)
        EX_TRY(selectLevels(0, preselected));

    const auto sourceBase = temporal ? scene.streamTail() - candidates : 0u;
    EX_TRY(scatterGrass(app, scene, sourceTransforms, sourceBase, [&](size_t node)
    {
        return candidate(node, grass.mesh, grass.material, grass.count());
    }));
    if (state.smoothLod)
    {
        if (groups > preselected)
            EX_TRY(selectLevels(preselected, groups - preselected));
        gpu.lodValid = true;
    }
    const Inputs bindings{.vertices = sourceTransforms, .instances = gpu.groups,
                          .extra = temporal ? gpu.history : scene.stream, .auxiliary = gpu.commands,
                          .constants = gpu.constants,
                          .storageAccess = {temporal ? Access::ReadWrite : Access::Input, Access::Input,
                                            temporal ? Access::Input : Access::Target, Access::Target},
                          .sync = ComputeSync::IndirectInstances};
    EX_TRY(app.dispatch(temporal ? "BistroGltfEarly.comp" : "BistroGltfCull.comp",
                        bindings, pass, groups, viewsToCull));

    if (scene.stats.bindless)
    {
        if (scene.stats.hiZ && !temporal)
            EX_TRY(filterOccluded(app, scene, rasterVP, view.eye, gpu.constants));

        const auto views = state.split || state.tileCount > 1 ? slices : temporal ? 3u : 2u;
        const auto bytes = views * count * sizeof(VkDrawIndexedIndirectCommand);
        if (!gpu.compacted || gpu.compacted->size() < bytes)
            EX_ASSIGN(gpu.compacted, app.frameStorage(bytes));
        if (!gpu.counts || gpu.counts->size() < views * sizeof(uint32_t))
            EX_ASSIGN(gpu.counts, app.frameStorage(views * sizeof(uint32_t)));

        EX_TRY(compactCommands(app, scene.gpu, pass, viewsToCull));
    }

    // Queue runs describe the cached submission plan, including commands with zero instances.
    ++queue.queues;
    queue.submitted = gpu.submitted;
    queue.ordered = gpu.ordered;

    // The recorded dispatch has not been submitted yet. Only inspect the previous use of this slot.
    if (scene.stats.feedback)
    {
        auto& stats = scene.stats;
        // Read only lists recorded in this completed slot. Cached tiles have stale counters.
        stats.cameraCommands = count;
        std::span<uint32_t> counters;
        if (stats.bindless)
        {
            EX_ASSIGN(counters, gpu.counts->mapped<uint32_t>());
            stats.cameraCommands = counters[1];
            if (temporal)
                stats.lateCommands = counters[2];
            if (stats.cameraCommands > count || stats.lateCommands > count)
                return fail(ErrorKind::InvalidState, "glTF indirect count exceeds batch capacity");
        }

        auto* commands = stats.bindless ? gpu.compacted : gpu.commands;
        std::span<VkDrawIndexedIndirectCommand> previous, source;
        EX_ASSIGN(previous, commands->mapped<VkDrawIndexedIndirectCommand>());
        EX_ASSIGN(source, gpu.commands->mapped<VkDrawIndexedIndirectCommand>());
        for (uint32_t i = 0; i < state.tileCount; ++i)
        {
            for (bool stationary : {false, true})
            {
                if (!((stationary ? slot.staticMask : slot.shadowMask) & (1u << i)))
                    continue;
                const auto list = state.shadowView(i, stationary);
                const auto draws = stats.bindless ? counters[list] : count;
                if (draws > count)
                    return fail(ErrorKind::InvalidState, "glTF shadow commands exceed tile capacity");
                stats.shadowCommands += draws;
                auto& tile = stats.tiles[i];
                for (const auto& draw : previous.subspan(list * count, draws))
                {
                    stats.shadowCasters += draw.instanceCount;
                    tile.triangles += draw.instanceCount * (draw.indexCount / 3);
                    app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                }
                // The original list retains each LOD slot after draw-count compaction.
                for (uint32_t j = 0; j < count; ++j)
                    tile.levels[j % stats.lodStride()] += source[list * count + j].instanceCount;
            }
            stats.shadowTriangles += stats.tiles[i].triangles;
            for (uint32_t level = 0; level < 3; ++level)
                stats.shadowLevels[level] += stats.tiles[i].levels[level];
        }
        if (stats.shadowLevels[0] + stats.shadowLevels[1] + stats.shadowLevels[2] != stats.shadowCasters)
            return fail(ErrorKind::InvalidState, "glTF shadow LOD and caster counts differ");

        const auto cameraDraw = [&](const VkDrawIndexedIndirectCommand& draw)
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
        };
        for (const auto& draw : previous.subspan(count, stats.cameraCommands))
            cameraDraw(draw);
        if (temporal)
        {
            stats.early = stats.visible;
            for (const auto& draw : previous.subspan(2 * count, stats.lateCommands))
                cameraDraw(draw);
            stats.late = stats.visible - stats.early;
        }
        if (stats.cameraTolerance > 0 || gpu.groundBatches || !scene.grassNodes.empty())
        {
            // The outgoing copy costs triangles but must not count as another visible object.
            const auto outgoing = [&](uint32_t viewIndex, uint32_t i)
            {
                return fadeBase ? source[fadeBase + (viewIndex - 1) * count + i].instanceCount : 0u;
            };
            const auto first = slot.hiZ && !temporal ? 2u : 1u;
            const auto last = temporal ? 2u : first;
            for (uint32_t passIndex = first; passIndex <= last; ++passIndex)
            {
                uint32_t fading = 0;
                for (uint32_t i = 0; i < count; ++i)
                {
                    const auto copies = source[passIndex * count + i].instanceCount;
                    const auto extra = outgoing(passIndex, i);
                    if (extra > copies)
                        return fail(ErrorKind::InvalidState, "glTF invalid LOD transition count");
                    stats.levels[i % stats.lodStride()] += copies - extra;
                    if (i / stats.lodStride() < gpu.groundBatches)
                    {
                        const auto& draw = source[passIndex * count + i];
                        const auto& batch = gpu.batches[i / stats.lodStride()];
                        if (draw.firstIndex == batch.lodIndices.z + batch.lodIndices.w)
                            stats.groundMorphs += copies;
                        else
                            stats.groundLevels[i % stats.lodStride()] += copies;
                        stats.groundTriangles += copies * (draw.indexCount / 3);
                    }
                    if (i / stats.lodStride() >= gpu.firstGrassBatch)
                        stats.grassLevels[i % stats.lodStride()] += copies - extra;
                    if (i / stats.lodStride() >= gpu.groundBatches && i / stats.lodStride() < gpu.firstGrassBatch)
                        stats.countGrove(scene.groveMaterials, gpu.batches[i / stats.lodStride()].materialIndex,
                                         i % stats.lodStride(), copies - extra);
                    fading += extra;
                }
                stats.fading += fading;
                if (temporal)
                {
                    auto& visible = passIndex == 1 ? stats.early : stats.late;
                    if (fading > visible)
                        return fail(ErrorKind::InvalidState, "glTF invalid temporal LOD transition count");
                    visible -= fading;
                }
            }
            if (stats.fading > stats.visible)
                return fail(ErrorKind::InvalidState, "glTF invalid visible LOD transition count");
            stats.visible -= stats.fading;
            queue.opaque -= stats.fading;
            if (stats.levels[0] + stats.levels[1] + stats.levels[2] != stats.visible)
                return fail(ErrorKind::InvalidState, "glTF LOD and draw counts differ");
        }
        else
            stats.levels[0] = stats.visible;
        if (slot.hiZ)
        {
            std::span<VkDrawIndexedIndirectCommand> frustum;
            EX_ASSIGN(frustum, gpu.commands->mapped<VkDrawIndexedIndirectCommand>());
            const auto draws = frustum.subspan(temporal ? 3 * count : count, temporal ? groups : count);
            stats.depthInstances = 0;
            for (uint32_t i = 0; i < draws.size(); ++i)
            {
                const auto& draw = draws[i];
                const auto extra = fadeBase && !temporal ? frustum[fadeBase + i].instanceCount : 0u;
                if (extra > draw.instanceCount)
                    return fail(ErrorKind::InvalidState, "glTF invalid depth LOD transition count");
                stats.depthInstances += draw.instanceCount - extra;
                if (!temporal)
                    app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
            }
            if (stats.depthInstances < stats.visible || stats.depthInstances > slot.active)
                return fail(ErrorKind::InvalidState, "glTF invalid occlusion counts");
            stats.occluded = stats.depthInstances - stats.visible;
        }
        if (slot.culling)
        {
            queue.tested += slot.active;
            queue.culled += slot.active - stats.visible;
        }
    }
    else if (!scene.stats.bindless)
        app._stats.draws += viewsToCull * count;
    slot = {true, queue.frustumCulling, scene.stats.bindless, scene.stats.hiZ,
            temporal, temporal && !gpu.historyValid, active, state.cameraSlices(), state.shadowSlices(),
            fadeBase, staticView, state.tileCount, state.shadowMask, state.staticMask};
    return {};
}

Result<> drawIndirect(RasterLesson& app, InstancedScene& scene, Texture* shadowMap,
                      SceneDrawStats& stats, ScenePass stage, uint32_t tile)
{
    const bool depthOnly = isShadow(stage);
    const bool reflected = stage == ScenePass::Reflection || stage == ScenePass::Shore;
    const auto& mirror = stage == ScenePass::Shore ? scene.shore : scene.mirror;
    const bool late = scene.stats.temporal && !depthOnly && stage != ScenePass::Early;
    const VkDeviceSize view = depthOnly ? scene.stats.shadowView(tile, stage == ScenePass::StaticShadow)
                                        : reflected ? 0 : late ? 2 : 1;
    auto& gpu = scene.gpu;
    const auto count = reflected ? mirror.count : scene.stats.commands;
    const auto stride = sizeof(VkDrawIndexedIndirectCommand);
    if (scene.stats.bindless)
    {
        // Keep the ordinary pipeline and bindings intact for CPU-sorted transparent objects.
        auto program = depthOnly ? shadow.program : surface.program;
        const bool motion = !depthOnly && surface.program.vertex == "BistroGltfMotion.vert";
        program.vertex = depthOnly ? "BistroGltfBindlessShadow.vert" :
                         motion ? "BistroGltfBindlessMotion.vert" : "BistroGltfBindless.vert";
        if (depthOnly)
            program.fragment = "BistroGltfBindlessShadow.frag";
        else
            program.fragment.insert(sizeof("BistroGltf") - 1, "Bindless");
        program.usesTextureTable = true;
        auto inputs = app.bindings;
        inputs.vertices = gpu.materialTable;
        if (!reflected && scene.stats.hiZ && !scene.stats.temporal && !depthOnly)
            inputs.instances = gpu.filtered;
        if (!depthOnly)
            inputs.textures[4] = shadowMap;
        EX_TRY(app.bindDraw(program, inputs));

        auto* compacted = reflected ? mirror.compacted : gpu.compacted;
        auto* counts = reflected ? mirror.counts : gpu.counts;
        app.issueIndirectCount(app.cmd, compacted->handle(), view * count * stride,
                               counts->handle(), view * sizeof(uint32_t), count, uint32_t(stride));
        ++app._stats.drawCalls;
        if (depthOnly)
            ++scene.stats.shadowDraws;
        else
            ++stats.draws;
        return {};
    }

    // Material descriptors and push constants are shared by all commands in a run.
    const auto materialAt = [&](uint32_t slot)
    {
        const auto slices = reflected ? mirror.stride : scene.stats.lodStride();
        const auto& batch = gpu.batches[slot / slices];
        if (!depthOnly && slot % slices == 2 && batch.lodErrors.w < 0.f)
            return uint32_t(-batch.lodErrors.w) - 1;
        return batch.materialIndex;
    };
    for (uint32_t first = 0; first < count;)
    {
        const auto material = materialAt(first);
        uint32_t end = first + 1;
        while (end < count && end - first < gpu.maxDraws &&
               materialAt(end) == material)
            ++end;

        EX_TRY(bindInstanceMaterial(app, scene.materials[material], shadowMap, depthOnly));
        const auto offset = (view * count + first) * stride;
        auto* commands = reflected ? mirror.commands : gpu.commands;
        app.issueIndirect(app.cmd, commands->handle(), offset, end - first, uint32_t(stride));
        ++app._stats.drawCalls;
        if (depthOnly)
            ++scene.stats.shadowDraws;
        else
            ++stats.draws;
        first = end;
    }
    return {};
}
