// Included by TerrainWindow. The distant ring reuses the tree atlas and
// the same planting sites as the detailed pages, but has one node per patch.
struct ForestPatch
{
    std::optional<glm::ivec2> cell;
    std::vector<mat4> trees;
};

struct ForestSample
{
    uint32_t first = UINT32_MAX;
    vec2 weights{};
};

std::array<ForestPatch, Terrain::forestSide * Terrain::forestSide> forestCache;
std::vector<ForestSample> forestSamples;
std::vector<Vertex> forestVertices;
std::array<bool, frames> forestDirty{};
uint32_t forestTrees{}, forestVisible{}, forestBuilt{}, forestMatched{};

ForestPatch& cachedPatch(glm::ivec2 cell)
{
    constexpr auto n = Terrain::forestSide;
    const auto wrap = [](int i) { return (i % n + n) % n; };
    return forestCache[wrap(cell.y) * n + wrap(cell.x)];
}

// The topology is immutable. Rasterize it once on the planting lattice
// (every fourth fine vertex), then interpolate only Y for occupied sites.
static constexpr int plantScale = int(HeightField::scale) / 4;
static constexpr int plantExtent = Terrain::forestSide * int(HeightField::extent) * plantScale;
static constexpr int plantPitch = 2 * plantExtent + 1;

void prepareForest(uint32_t limit)
{
    forestVertices.resize(Terrain::forestPatches * limit * 4);
    forestSamples.resize(plantPitch * plantPitch);
    const auto point = [&](uint32_t index)
    {
        const auto p = horizon[horizonIndices[index]].position;
        return vec2(p.x, p.z) * float(plantScale) + float(plantExtent);
    };
    const auto det = [](vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; };
    for (uint32_t i = 0; i < horizonIndices.size(); i += 3)
    {
        const vec2 a = point(i), b = point(i + 1), c = point(i + 2);
        const auto lo = glm::ivec2(ceil(max(min(a, min(b, c)), vec2(0))));
        const auto hi = glm::ivec2(floor(min(max(a, max(b, c)), vec2(plantPitch - 1))));
        const float area = det(b - a, c - a);
        for (int z = lo.y; z <= hi.y; ++z)
            for (int x = lo.x; x <= hi.x; ++x)
            {
                const vec2 p = vec2(x, z) - a;
                const float u = det(p, c - a) / area, v = det(b - a, p) / area;
                if (u >= 0.f && v >= 0.f && u + v <= 1.f)
                    forestSamples[z * plantPitch + x] = {i, {u, v}};
            }
    }
}

Result<> updateForest(Terrain& terrain, InstancedScene& scene)
{
    const auto& species = terrain.grove->trees;
    const auto& box = scene.ranges[species.mesh].bounds;
    const auto radius = GroveImpostor::radius(box);
    forestVisible = forestTrees = 0;
    uint32_t patch = 0;
    for (int z = -Terrain::forestRadius; z <= Terrain::forestRadius; ++z)
        for (int x = -Terrain::forestRadius; x <= Terrain::forestRadius; ++x)
        {
            if (std::abs(x) <= 1 && std::abs(z) <= 1)
                continue;
            const auto cell = center + glm::ivec2(x, z);
            auto& cache = cachedPatch(cell);
            if (cache.cell != cell)
            {
                cache.cell = cell;
                cache.trees.clear();
                terrain.clearing = subject && cell == glm::ivec2(0);
                terrain.scatterGrove(terrain.pageSeed(cell), [&](const Grove::Species&, bool, const mat4& model)
                {
                    cache.trees.push_back(model);
                }, cell);
                ++forestBuilt;
            }

            const auto node = terrain.forestNode + patch + 1;
            auto& range = scene.ranges[terrain.forestMesh + patch];
            const auto base = patch++ * species.limit * 4;
            scene.graph.setVisible(node, !cache.trees.empty());
            range.count = uint32_t(cache.trees.size()) * 6;
            if (cache.trees.empty())
                continue;
            scene.graph.setLocal(node, translate(mat4(1), origin()));
            ++forestVisible;
            forestTrees += uint32_t(cache.trees.size());
            vec3 lower(FLT_MAX), upper(-FLT_MAX);
            auto index = base;
            for (const mat4& tree : cache.trees)
            {
                const vec2 p = vec2(x, z) * width + vec2(tree[3].x, tree[3].z);
                const auto grid = glm::ivec2(p * float(plantScale)) + plantExtent;
                const auto& sample = forestSamples[grid.y * plantPitch + grid.x];
                if (sample.first == UINT32_MAX)
                    return fail(ErrorKind::InvalidState, "Missing forest triangle on horizon");
                const auto y = [&](int j) { return horizon[horizonIndices[sample.first + j]].position.y; };
                const auto ground = y(0) + sample.weights.x * (y(1) - y(0)) + sample.weights.y * (y(2) - y(0));
                const vec2 size = vec2(length(vec3(tree[0])), tree[1].y) * radius;
                const float yaw = std::atan2(tree[2].x, tree[0].x);
                const vec3 pivot(p.x, ground + tree[1].y * box.center.y, p.y);
                // Enclose the quad at any of the sixteen atlas orientations.
                const vec3 reach = 1.415f * vec3(size.x, size.y, size.x);
                lower = min(lower, pivot - reach);
                upper = max(upper, pivot + reach);
                for (auto sign : {vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1)})
                {
                    const auto packed = std::bit_cast<float>(glm::packHalf2x16(sign * size));
                    forestVertices[index++] = {pivot, vec3(0, 1, 0), {packed, yaw}};
                }
            }
            range.bounds = {(lower + upper) * .5f, (upper - lower) * .5f};
        }
    forestDirty.fill(true);
    std::printf("glTF forest | patches %u/%d | trees %u | rebuilt %u | matched %u\n",
                forestVisible, Terrain::forestPatches, forestTrees, forestBuilt, forestMatched);
    return {};
}
