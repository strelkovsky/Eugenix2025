#include "Engine/Geometry/MeshOptimizer.h"
#include "Engine/Geometry/MeshLod.h"
#include "Engine/Geometry/Primitives.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <vector>

namespace
{
    using namespace Eugenix::Geometry;
    int failures{};

    void check(bool passed, const char* message)
    {
        if (!passed)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    void checkGrid(std::span<const uint32_t> indices, size_t cells)
    {
        const size_t stride = cells + 1;
        std::vector<bool> used(stride * stride);
        for (auto index : indices)
        {
            if (index >= used.size())
            {
                check(false, "Grid index out of bounds");
                return;
            }
            used[index] = true;
        }
        for (size_t i = 0; i < used.size(); ++i)
        {
            const size_t x = i % stride, y = i / stride;
            if (x == 0 || x == cells || y == 0 || y == cells)
                check(used[i], "Grid lost a locked border");
        }
    }

    // Preserve the full ordered vertex payload of every triangle, including duplicate faces and seams.
    using Triangle = std::array<std::array<float, 12>, 3>;
    std::vector<Triangle> triangles(const MeshData& mesh)
    {
        std::vector<Triangle> result(mesh.indices.size() / 3);
        for (size_t i = 0; i < mesh.indices.size(); ++i)
        {
            if (mesh.indices[i] >= mesh.vertices.size())
                return {};
            const auto& v = mesh.vertices[mesh.indices[i]];
            result[i / 3][i % 3] = {v.position.x, v.position.y, v.position.z, v.normal.x,
                                    v.normal.y,   v.normal.z,   v.uv.x,       v.uv.y,
                                    v.tangent.x,  v.tangent.y,  v.tangent.z,  v.tangent.w};
        }
        std::sort(result.begin(), result.end());
        return result;
    }
} // namespace

int main()
{
    auto plane = CreatePlane(2, 2, 12, 12);
    if (!plane)
        return 1;
    auto& source = *plane;
    const auto vertices = std::span<const Vertex>(source.vertices);
    size_t previous = source.indices.size(), emitted = 0;
    const auto generated =
        GenerateLods(vertices, source.indices, true,
                     [&](size_t index, std::span<const uint32_t> indices, float error)
                     {
                         check(index == emitted++ && !indices.empty() && indices.size() % 3 == 0 &&
                                   indices.size() < previous,
                               "LOD count did not decrease");
                         check(std::isfinite(error) && error >= 0, "Invalid LOD error");
                         previous = indices.size();
                         checkGrid(indices, 12);
                     });
    check(generated && emitted == 2, "Expected two simplifications of the grid");
    const auto unexpected = [](auto, auto, auto) { check(false, "Unexpected LOD output"); };
    check(GenerateLods(vertices, std::span(source.indices).first(3), false, unexpected).has_value(),
          "Small primitive rejected");
    check(!GenerateLods(vertices, {}, false, unexpected), "Empty LOD mesh accepted");

    // Alternating UVs make the attribute cost dominate on an otherwise flat grid.
    // The pinned meshoptimizer should recover useful LODs while keeping the perimeter locked.
    constexpr size_t cells = 64, stride = cells + 1;
    auto tiled = CreatePlane(2, 2, cells, cells);
    if (!tiled)
        return 1;
    for (size_t i = 0; i < tiled->vertices.size(); ++i)
    {
        const size_t x = i % stride, y = i / stride;
        tiled->vertices[i].uv = {float(x % 2) * 32.f, float(y % 2) * 32.f};
    }

    auto simplify = [&](LodErrorMode mode, LodWeights weights = {})
    {
        size_t best = tiled->indices.size();
        const auto reduced = GenerateLods(
            std::span<const Vertex>(tiled->vertices), tiled->indices, false,
            [&](size_t, std::span<const uint32_t> indices, float error)
            {
                check(!indices.empty() && indices.size() < best && indices.size() % 3 == 0,
                      "Invalid simplified grid");
                check(std::isfinite(error) && error >= 0.f && error <= .1f, "Invalid grid error");
                best = indices.size();
                checkGrid(indices, cells);
            },
            mode, LodGeneration::Independent, weights);
        check(reduced.has_value(), "UV grid simplification failed");
        return best / 3;
    };
    const auto standard = simplify(LodErrorMode::Standard);
    const auto clamped = simplify(LodErrorMode::Clamped);
    std::printf("UV grid | %zu original | %zu standard | %zu clamped triangles\n",
                tiled->indices.size() / 3, standard, clamped);
    check(clamped < standard, "Clamping did not reduce the high-variance UV grid");

    const auto noUv = simplify(LodErrorMode::Standard, {.1f, 0.f});
    const auto niagara = simplify(LodErrorMode::Standard, {1.f, 0.f});
    check(noUv < standard && niagara == noUv, "Ignoring UVs did not unblock the tiled grid");
    check(simplify(LodErrorMode::Standard, {1.f, 1.f}) == standard, "Unit weights lost the UV cost");

    // Keep the plane and indices fixed, now alternating only the normals.
    for (size_t i = 0; i < tiled->vertices.size(); ++i)
    {
        const float x = i % stride % 2 ? .25f : -.25f;
        const float z = i / stride % 2 ? .25f : -.25f;
        tiled->vertices[i].normal = glm::normalize(glm::vec3(x, 1.f, z));
        tiled->vertices[i].uv = {};
    }
    const auto light = simplify(LodErrorMode::Standard, {.1f, 0.f});
    const auto unit = simplify(LodErrorMode::Standard, {1.f, 0.f});
    std::printf("LOD weights | UV ignored %zu | normal 0.1 / 1.0 %zu / %zu triangles\n", noUv, light, unit);
    check(unit > light, "Normal weight did not affect simplification");

    for (auto weights : {LodWeights{-.1f, 1.f}, LodWeights{1.f, -1.f},
                         LodWeights{std::numeric_limits<float>::quiet_NaN(), 1.f},
                         LodWeights{.1f, std::numeric_limits<float>::infinity()}})
        check(!GenerateLods(vertices, source.indices, false, unexpected, LodErrorMode::Standard,
                            LodGeneration::Independent, weights),
              "Invalid LOD weights accepted");

    // A curved surface gives a nonzero first-step error. Replay the second step
    // starting at LOD1 to check both ancestry and accumulation in scene units.
    auto curved = CreatePlane(8, 8, 32, 32);
    if (!curved)
        return 1;
    for (auto& vertex : curved->vertices)
        vertex.position.y = .03f * glm::dot(vertex.position, vertex.position);
    const auto curvedVertices = std::span<const Vertex>(curved->vertices);
    const auto originalIndices = curved->indices;
    for (bool optimize : {false, true})
    {
        std::array<std::vector<uint32_t>, 2> levels;
        std::array<float, 2> errors{};
        const auto mode = optimize ? LodErrorMode::Clamped : LodErrorMode::Standard;
        const auto chain = GenerateLods(
            curvedVertices, curved->indices, optimize,
            [&](size_t i, std::span<const uint32_t> ids, float error)
            {
                const auto input = i ? levels[i - 1].size() : originalIndices.size();
                check(!ids.empty() && ids.size() % 3 == 0 && ids.size() * 100 < input * 85 &&
                          ids.size() <= input * 3 / 5 && ids.size() + 6 >= input * 3 / 5,
                      "Unexpected progressive LOD target");
                checkGrid(ids, 32);
                levels[i].assign(ids.begin(), ids.end());
                errors[i] = error;
            },
            mode, LodGeneration::Progressive);
        check(chain && curved->indices == originalIndices && errors[0] > 0 && std::isfinite(errors[1]) &&
                  errors[1] >= 1.5f * errors[0],
              "Progressive LOD changed LOD0 or lost accumulated error");

        bool matched = false;
        const auto replay = GenerateLods(
            curvedVertices, levels[0], optimize,
            [&](size_t i, std::span<const uint32_t> ids, float error)
            {
                if (!i)
                    matched = std::ranges::equal(ids, levels[1]) &&
                              errors[1] == std::max(errors[0] * 1.5f, error);
            },
            mode, LodGeneration::Progressive);
        check(replay && matched, "LOD2 differs from simplifying LOD1");
    }

    MeshLods lods{{{123, 300, .01f}, {423, 150, .04f}}};
    check(SelectLod(lods, 0, 1000, 1) == 0 && SelectLod(lods, 9, 1000, 1) == 0 &&
              SelectLod(lods, 11, 1000, 1) == 1 && SelectLod(lods, 41, 1000, 1) == 2,
          "Incorrect LOD based on projected error");
    check(SelectLod(lods, 41, 2000, 1) == 1 && SelectLod(lods, 41, 1000, 0) == 0,
          "Resolution or pixel budget ignored");
    check(SelectLod(lods, 10, 1000, .5f) == 0 && SelectLod(lods, 10, 1000, 1.f) == 1 &&
              SelectLod(lods, 10, 1000, 2.f) == 1 && SelectLod(lods, 10, 1000, 4.f) == 2,
          "Incorrect LOD at pixel budget thresholds");
    check(SelectLod(lods, 10, 2000, 2.f) == SelectLod(lods, 10, 1000, 1.f) &&
              SelectLod(lods, 0, 1000, 512.f) == 0 && SelectLod(lods, 1000, 1000, 0.f) == 0,
          "Pixel budget changed LOD0 override or did not scale with resolution");
    lods.back() = {};
    check(SelectLod(lods, 100, 1000, 1) == 1 && SelectLod({}, 100, 1000, 1) == 0, "Missing LOD selected");
    const auto seam = uint32_t(source.vertices.size());
    source.vertices.push_back(source.vertices.front());
    source.vertices.back().uv.x += 1;
    source.vertices.back().tangent.w = -1;
    source.indices.insert(source.indices.end(), {seam, 1, 2, seam, 1, 2});
    source.vertices.push_back({}); // Unreferenced.
    const auto original = triangles(source);
    for (auto mode :
         {MeshOptimization::Disabled, MeshOptimization::VertexCache, MeshOptimization::CacheAndFetch})
    {
        auto mesh = source;
        MeshOptimizationStats stats;
        auto used = OptimizeMesh(std::span(mesh.vertices), mesh.indices, mode, &stats);
        if (!used)
            return 1;
        const bool fetch = mode == MeshOptimization::CacheAndFetch;
        check(*used == source.vertices.size() - (fetch ? 1 : 0), "Unexpected vertex compaction");
        mesh.vertices.resize(*used);
        check(triangles(mesh) == original, "Triangle attributes or winding changed");
        check(stats.before.vertices == source.vertices.size() && stats.after.vertices == *used &&
                  stats.after.triangles == original.size(),
              "Unexpected simulation counts");
        if (mode == MeshOptimization::Disabled)
            check(mesh.indices == source.indices, "Disabled optimizer reordered indices");
        if (fetch)
        {
            uint32_t next = 0;
            for (auto index : mesh.indices)
            {
                check(index <= next, "Vertices are not ordered by first use");
                if (index == next)
                    ++next;
            }
            check(next == *used, "Unreferenced vertex left after fetch");
        }
    }

    std::array<uint32_t, 3> bad{1, 2, uint32_t(source.vertices.size())};
    const auto copy = bad;
    check(!GenerateLods(std::span<const Vertex>(source.vertices), bad, false, unexpected),
          "Out-of-range LOD index accepted");
    check(!OptimizeMesh(std::span(source.vertices), bad) && bad == copy, "Out-of-range index accepted");
    check(!OptimizeMesh(std::span(source.vertices), std::span(bad).first(2)), "Partial triangle accepted");
    check(!OptimizeMesh(std::span(source.vertices), {}), "Empty triangle list accepted");
    return failures ? 1 : 0;
}
