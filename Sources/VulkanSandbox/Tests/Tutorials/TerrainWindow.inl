// Included by GltfViewerApp. The topology and the scene graph stay fixed.
// A slot owns the same 64 index ranges throughout the lifetime of the scene.
struct TerrainWindow
{
    static constexpr int side = 3;
    static constexpr float width = 2.f * HeightField::extent;
    static constexpr size_t frames = Swapchain::MAX_FRAMES_IN_FLIGHT;
    struct Vertex
    {
        vec3 position, normal;
        vec2 uv;
    };
    struct Prepared
    {
        glm::ivec2 cell{};
        std::vector<Vertex> vertices;
        std::shared_ptr<HeightField> field;
        std::array<Math::BoundingBox, HeightField::chunkCount> bounds;
        std::array<vec2, HeightField::chunkCount> errors;
        std::vector<mat4> trees, bushes;

        const Vertex& vertex(uint32_t x, uint32_t z) const
        {
            constexpr auto n = HeightField::chunkSide, count = HeightField::across;
            const auto cx = std::min(x / n, count - 1), cz = std::min(z / n, count - 1);
            const auto first = (cz * count + cx) * (vertices.size() / HeightField::chunkCount);
            return vertices[first + (z - cz * n) * (n + 1) + x - cx * n];
        }
    };
    struct Page : Prepared
    {
        bool ready{};
        std::array<Buffer*, frames> planes{};
        std::array<bool, frames> dirty{};
    };

    std::array<Page, side * side> pages;
    std::array<Buffer*, frames> streams{};
    std::vector<Vertex> horizon;
    std::vector<uint32_t> horizonIndices;
    std::array<bool, frames> horizonDirty{};
    std::vector<Vertex> water;
    std::array<bool, frames> waterDirty{};
    uint32_t prefetched{};
    std::vector<glm::ivec2> retain;
    glm::ivec2 center{};
    uint32_t loaded{}, replaced{}, uploads{}, trees{}, bushes{};
    size_t bytes{};

    static size_t slot(glm::ivec2 cell)
    {
        const auto wrap = [](int i) { return (i % side + side) % side; };
        return wrap(cell.y) * side + wrap(cell.x);
    }

    vec3 origin() const { return vec3(center.x, 0, center.y) * width; }

    Status updateHorizon(const Terrain& terrain, InstancedScene& scene)
    {
        const auto offset = origin();
        scene.graph.setLocal(terrain.horizonNode + 1, translate(mat4(1), offset));
        for (auto& vertex : horizon)
        {
            const vec2 p(vertex.position.x, vertex.position.z);
            const auto local = p - floor(p / width + .5f) * width;
            vertex.position.y = terrain.streamHeight(p + vec2(offset.x, offset.z), local, terrain.sourceHeight.get());
            vertex.normal = vec3(0);
        }
        for (size_t i = 0; i < horizonIndices.size(); i += 3)
        {
            auto& a = horizon[horizonIndices[i]];
            auto& b = horizon[horizonIndices[i + 1]];
            auto& c = horizon[horizonIndices[i + 2]];
            const auto n = cross(b.position - a.position, c.position - a.position);
            if (!(n.y > 0.f))
                return fail(ErrorKind::InvalidState, "Invalid terrain horizon winding");
            a.normal += n;
            b.normal += n;
            c.normal += n;
        }

        // Preserve the full perimeter of the detailed terrain, including
        // per-page corner ownership at the positive and negative boundaries.
        for (size_t i = 0; i < horizon.size(); ++i)
        {
            auto& v = horizon[i];
            if (i >= 4 * TerrainHorizon::segments)
            {
                v.normal = normalize(v.normal);
                continue;
            }
            const vec2 p(v.position.x, v.position.z);
            const auto delta = clamp(floor(p / width + .5f), vec2(-1), vec2(1));
            const auto& page = pages[slot(center + glm::ivec2(delta))];
            const auto grid = glm::uvec2((p - delta * width + HeightField::extent) * HeightField::scale);
            const auto& edge = page.vertex(grid.x, grid.y);
            if (v.position.y != edge.position.y)
                return fail(ErrorKind::InvalidState, "Terrain horizon edge mismatch");
            v.normal = edge.normal;
        }
        const auto bounds = Geometry::ComputeBounds(horizon, &Vertex::position);
        if (!bounds)
            return fail(ErrorKind::InvalidState, "Invalid terrain horizon bounds");
        scene.ranges[terrain.horizonMesh].bounds = bounds->box;
        horizonDirty.fill(true);
        return {};
    }

    // The annulus has exactly the horizon's vertex order. Inside it, water
    // samples the immutable detailed grid, independent of the current LOD.
    void updateWater(const Terrain& terrain, InstancedScene& scene)
    {
        scene.graph.setLocal(terrain.waterNode + 1, translate(mat4(1), origin()));
        const auto params = terrain.shading.water;
        uint32_t submerged = 0;
        for (size_t i = 0; i < water.size(); ++i)
        {
            auto& v = water[i];
            float ground;
            if (i < horizon.size())
                ground = horizon[i].position.y;
            else
            {
                const vec2 p(v.position.x, v.position.z);
                const auto delta = floor(p / width + .5f);
                const auto& page = pages[slot(center + glm::ivec2(delta))];
                const auto grid = glm::uvec2((p - delta * width + HeightField::extent) * HeightField::scale);
                ground = page.vertex(grid.x, grid.y).position.y;
            }
            v.uv = {params.x - ground, 0.f};
            submerged += v.uv.x > 0.f;
        }
        waterDirty.fill(true);
        std::printf("glTF water | level %.3f | shore %.3f | waves %.2f | submerged %u/%zu\n",
                    params.x, params.y, params.z, submerged, water.size());
    }

#include "TerrainForest.inl"

    bool stitched() const
    {
        constexpr auto n = HeightField::cells;
        for (const auto& page : pages)
            for (auto step : {glm::ivec2(1, 0), glm::ivec2(0, 1)})
            {
                const auto cell = page.cell + step;
                const auto& neighbor = pages[slot(cell)];
                if (neighbor.cell != cell)
                    continue;
                for (uint32_t j = 0; j <= n; ++j)
                {
                    const auto& a = step.x ? page.vertex(n, j) : page.vertex(j, n);
                    const auto& b = step.x ? neighbor.vertex(0, j) : neighbor.vertex(j, 0);
                    if (a.position.y != b.position.y || a.normal != b.normal)
                        return false;
                }
            }
        return true;
    }

    // Only the worker touches the generator. Vulkan, graph nodes and resident
    // pages belong to the render thread, including during scene teardown.
    Terrain generator;
    bool subject{};
    std::optional<TerrainMorph> morph;
    uint32_t morphIndices{};
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<glm::ivec2> requested;
    std::vector<Prepared> pending;
    bool stopping{};
    std::jthread worker;

    ~TerrainWindow()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        // worker is destroyed (and joined) before all other members.
    }

    Prepared build(glm::ivec2 cell)
    {
        Prepared page;
        page.cell = cell;
        auto& terrain = generator;
        terrain.clearing = subject && cell == glm::ivec2(0);
        const auto ground = terrain.grid(cell, terrain.sourceHeight.get());
        page.field = terrain.field;
        Geometry::MeshData transition;
        size_t chunk = 0;
        const auto append = [&](const Geometry::MeshData& data)
        {
            for (const auto& v : data.vertices)
                page.vertices.push_back({v.position, v.normal, v.uv});
        };
        terrain.split(ground, [&](const Geometry::MeshData& part, const HeightField::Chunk& levels)
        {
            const auto bounds = part.Bounds();
            transition.vertices.clear();
            transition.indices.clear();
            if (!bounds || morph->append(transition, part) != morphIndices)
                return;
            page.bounds[chunk] = bounds->box;
            page.errors[chunk++] = {levels[0].error, levels[1].error};
            append(part);
            append(transition);
        });
        if (terrain.grove)
        {
            terrain.scatterGrove(cell, [&](const Grove::Species&, bool tree, const mat4& model)
            {
                (tree ? page.trees : page.bushes).push_back(model);
            });
        }
        return page;
    }

    void run()
    {
        std::unique_lock lock(mutex);
        while (!stopping)
        {
            const auto next = std::ranges::find_if(requested, [&](auto cell)
            {
                return std::ranges::find(pending, cell, &Prepared::cell) == pending.end();
            });
            if (next == requested.end())
            {
                changed.wait(lock);
                continue;
            }

            const auto cell = *next;
            lock.unlock();
            auto page = build(cell);
            lock.lock();
            if (std::ranges::find(requested, cell) != requested.end())
                pending.push_back(std::move(page));
            changed.notify_all();
        }
    }

    void schedule(vec2 local)
    {
        // Queue missing residents first. Near a corner either axis can
        // cross first, so include both complete strips and their corner.
        retain.clear();
        std::vector<glm::ivec2> next;
        const auto add = [&](int x, int z)
        {
            const auto cell = center + glm::ivec2(x, z);
            const auto& page = pages[slot(cell)];
            if (!page.ready || page.cell != cell)
                next.push_back(cell);
            else if (std::abs(x) > 1 || std::abs(z) > 1)
                retain.push_back(cell);
        };
        for (int z = -1; z <= 1; ++z)
            for (int x = -1; x <= 1; ++x)
                add(x, z);
        const auto required = next.size();
        const int dx = local.x > .3f ? 2 : local.x < -.3f ? -2 : 0;
        const int dz = local.y > .3f ? 2 : local.y < -.3f ? -2 : 0;
        for (int i = -1; i <= 1; ++i)
        {
            if (dx)
                add(dx, i);
            if (dz)
                add(i, dz);
        }
        if (dx && dz)
            add(dx, dz);

        std::lock_guard lock(mutex);
        for (size_t i = 0; i < required; ++i)
            if (std::ranges::find(pending, next[i], &Prepared::cell) != pending.end())
                ++prefetched;
        if (next == requested)
            return;
        requested = std::move(next);
        std::erase_if(pending, [&](const Prepared& p)
        {
            return std::ranges::find(requested, p.cell) == requested.end();
        });
        changed.notify_all();
    }

    Prepared take(glm::ivec2 cell, Page& old)
    {
        // A camera cut may outrun prefetch. Never draw the old slot at a
        // new location or leave a hole while waiting for the replacement.
        std::unique_lock lock(mutex);
        const auto find = [&] { return std::ranges::find(pending, cell, &Prepared::cell); };
        changed.wait(lock, [&] { return find() != pending.end(); });
        auto it = find();
        auto page = std::move(*it);
        // The outgoing strip is often exactly what a reverse crossing
        // would need. Keep it until the camera leaves the prefetch band.
        if (old.ready && std::ranges::find(retain, old.cell) != retain.end())
        {
            requested.push_back(old.cell);
            *it = std::move(static_cast<Prepared&>(old));
        }
        else
            pending.erase(it);
        std::erase(requested, cell);
        return page;
    }

};

std::optional<TerrainWindow> _window;

Status prepareWindow(const Assets::Gltf::Scene& source)
{
    auto& w = _window.emplace();
    auto& terrain = *_terrain;
    if (_scene.pages.size() != w.pages.size() || _scene.mesh.layout.strides[0] != sizeof(TerrainWindow::Vertex))
        return fail(ErrorKind::InvalidState, "Invalid streamed vertex layout");
    w.morph.emplace(source.meshes[terrain.mesh], terrain.chunks.front());
    w.streams[0] = _scene.mesh.streams[0];
    // Each frame slot is written only after its fence has signalled. Copy
    // immutable vertices (subject and plants) once, outside the render loop.
    auto data = w.streams[0]->mapped<uint8_t>();
    if (!data)
        return std::unexpected(data.error());
    for (uint32_t f = 1; f < frameCount(); ++f)
        EX_ASSIGN(w.streams[f], storage(data->size(), data->data()));
    for (size_t i = 0; i < w.pages.size(); ++i)
    {
        _scene.pages[i].node = terrain.pageNodes[i] + 1;
        if (_grass)
            for (uint32_t f = 0; f < frameCount(); ++f)
                EX_ASSIGN(w.pages[i].planes[f], storage(terrain.field->planes.size() * sizeof(vec4)));
    }
    if (terrain.horizon)
    {
        const auto& mesh = source.meshes[terrain.horizonMesh];
        w.horizon.reserve(mesh.vertices.size());
        for (const auto& v : mesh.vertices)
            w.horizon.push_back({v.position, v.normal, v.uv});
        w.horizonIndices = mesh.indices;
        std::printf("glTF horizon | radius %.0f | edge %u | vertices %zu | triangles %zu | fog %.3f\n",
                    TerrainHorizon::outer, 4 * TerrainHorizon::segments, w.horizon.size(),
                    w.horizonIndices.size() / 3, terrain.shading.distanceFog);
    }
    if (terrain.forest)
        w.prepareForest(terrain.grove->trees.limit);
    if (terrain.waterMesh != UINT32_MAX)
    {
        const auto& mesh = source.meshes[terrain.waterMesh];
        w.water.reserve(mesh.vertices.size());
        for (const auto& v : mesh.vertices)
            w.water.push_back({v.position, v.normal, {}});
        _scene.materials[terrain.waterMaterial].factors.flags.y |= MaterialFactors::Water;
        _scene.waterObject = InstancedScene::Object{terrain.waterNode + 1, terrain.waterMesh,
                                                   uint32_t(terrain.waterMaterial)};
        VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        info.queryType = VK_QUERY_TYPE_OCCLUSION;
        info.queryCount = frameCount();
        EX_TRY(checkResult(vkCreateQueryPool(_vk.device, &info, nullptr, &_scene.waterQueries),
                           "vkCreateQueryPool (water visibility)"));
    }
    w.generator = terrain;
    if (!terrain.forest)
        std::vector<uint8_t>().swap(terrain.splat.pixels);
    w.subject = !_file.empty();
    w.morphIndices = _scene.ranges[terrain.mesh].morphIndices;
    w.worker = std::jthread([&w] { w.run(); });
    return {};
}

Status installPage(size_t slot, glm::ivec2 cell)
{
    auto& w = *_window;
    auto& page = w.pages[slot];
    static_cast<TerrainWindow::Prepared&>(page) = w.take(cell, page);
    if (page.vertices.size() != _scene.pageVertices)
        return fail(ErrorKind::InvalidState, "Streamed terrain topology mismatch");

    const auto& terrain = *_terrain;
    auto& target = _scene.pages[slot];
    auto& graph = _scene.graph;
    const auto offset = vec3(cell.x, 0, cell.y) * TerrainWindow::width;
    graph.setLocal(target.node, translate(mat4(1), offset));
    target.field = page.field;
    for (size_t i = 0; i < HeightField::chunkCount; ++i)
    {
        auto& range = _scene.ranges[terrain.mesh + slot * HeightField::chunkCount + i];
        range.bounds = page.bounds[i];
        range.lods[0].error = page.errors[i].x;
        range.lods[1].error = page.errors[i].y;
    }
    if (terrain.grove)
    {
        if (terrain.forest)
        {
            // Validate sparse placement against the full grid on promotion.
            auto& cache = w.cachedPatch(cell);
            if (cache.cell == cell)
            {
                if (cache.trees != page.trees)
                    return fail(ErrorKind::InvalidState, "Forest placement changed during promotion");
                ++w.forestMatched;
            }
            cache.cell = cell;
            cache.trees = page.trees;
        }
        auto node = terrain.plantNodes[slot] + 1;
        const auto place = [&](const std::vector<mat4>& plants, uint32_t limit)
        {
            for (uint32_t j = 0; j < limit; ++j, ++node)
            {
                if (j < plants.size())
                    graph.setLocal(node, plants[j]);
                graph.setVisible(node, j < plants.size());
            }
        };
        place(page.trees, terrain.grove->trees.limit);
        place(page.bushes, terrain.grove->bushes.limit);
    }
    page.ready = true;
    page.dirty.fill(true);
    ++w.loaded;
    ++w.replaced;
    return {};
}

Status streamTerrain(vec3 eye)
{
    auto& w = *_window;
    // Bound the conversion to integer grid coordinates and preserve the
    // exact 1/32 vertex spacing in the viewer's single-precision world.
    if (!(std::abs(eye.x) < 131072.f && std::abs(eye.z) < 131072.f))
        return fail(ErrorKind::InvalidState, "Terrain streaming camera outside supported range");

    const auto position = vec2(eye.x, eye.z) / TerrainWindow::width;
    w.center = glm::ivec2(floor(position + .5f));
    w.schedule(position - vec2(w.center));
    w.replaced = w.uploads = w.trees = w.bushes = 0;
    w.bytes = 0;
    w.forestBuilt = w.forestMatched = 0;
    _scene.mesh.streams[0] = w.streams[_frameIndex];
    for (int z = -1; z <= 1; ++z)
        for (int x = -1; x <= 1; ++x)
        {
            const auto cell = w.center + glm::ivec2(x, z);
            const auto i = TerrainWindow::slot(cell);
            auto& page = w.pages[i];
            if (!page.ready || page.cell != cell)
                EX_TRY(installPage(i, cell));

            auto& target = _scene.pages[i];
            target.planes = page.planes[_frameIndex];
            w.trees += uint32_t(page.trees.size());
            w.bushes += uint32_t(page.bushes.size());
            if (!page.dirty[_frameIndex])
                continue;
            const size_t base = _scene.firstPageVertex + i * _scene.pageVertices;
            const auto bytes = page.vertices.size() * sizeof(TerrainWindow::Vertex);
            EX_TRY(_scene.mesh.streams[0]->write(page.vertices.data(), bytes, base * sizeof(TerrainWindow::Vertex)));
            w.bytes += bytes;
            if (target.planes)
            {
                const auto planeBytes = target.field->planes.size() * sizeof(vec4);
                EX_TRY(target.planes->write(target.field->planes.data(), planeBytes));
                w.bytes += planeBytes;
            }
            page.dirty[_frameIndex] = false;
            ++w.uploads;
        }
    if (w.replaced)
    {
        if (!w.stitched())
            return fail(ErrorKind::InvalidState, "Streamed terrain edge mismatch");
        if (_terrain->horizon)
            EX_TRY(w.updateHorizon(*_terrain, _scene));
        if (_terrain->forest)
            EX_TRY(w.updateForest(*_terrain, _scene));
        if (!w.water.empty())
            w.updateWater(*_terrain, _scene);
        // Retired slots have unrelated bounds, transforms and occlusion history.
        _scene.invalidateBatches();
        _scene.resetHistory();
        _cameraCut = true;
        std::printf("glTF stream | center %d %d | resident %zu | generated %u | retained %zu | total %u | trees %u | bushes %u | prefetched %u\n",
                    w.center.x, w.center.y, w.pages.size(), w.replaced, w.pages.size() - w.replaced, w.loaded,
                    w.trees, w.bushes, w.prefetched);
    }
    if (w.horizonDirty[_frameIndex])
    {
        // The annulus follows the last page in the shared vertex stream.
        const auto base = _scene.firstPageVertex + w.pages.size() * _scene.pageVertices;
        const auto bytes = w.horizon.size() * sizeof(TerrainWindow::Vertex);
        EX_TRY(_scene.mesh.streams[0]->write(w.horizon.data(), bytes, base * sizeof(TerrainWindow::Vertex)));
        w.bytes += bytes;
        w.horizonDirty[_frameIndex] = false;
    }
    if (w.forestDirty[_frameIndex])
    {
        const auto base = _scene.firstPageVertex + w.pages.size() * _scene.pageVertices + w.horizon.size();
        const auto bytes = w.forestVertices.size() * sizeof(TerrainWindow::Vertex);
        EX_TRY(_scene.mesh.streams[0]->write(w.forestVertices.data(), bytes, base * sizeof(TerrainWindow::Vertex)));
        w.bytes += bytes;
        w.forestDirty[_frameIndex] = false;
    }
    if (w.waterDirty[_frameIndex])
    {
        const auto base = _scene.firstPageVertex + w.pages.size() * _scene.pageVertices +
                          w.horizon.size() + w.forestVertices.size();
        const auto bytes = w.water.size() * sizeof(TerrainWindow::Vertex);
        EX_TRY(_scene.mesh.streams[0]->write(w.water.data(), bytes, base * sizeof(TerrainWindow::Vertex)));
        w.bytes += bytes;
        w.waterDirty[_frameIndex] = false;
    }
    return {};
}
