#include "Engine/Geometry/MeshOptimizer.h"
#include "Engine/Geometry/MeshLod.h"
#include "Engine/Geometry/Primitives.h"

#include <algorithm>
#include <array>
#include <cstdio>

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
                         for (auto vertex : indices)
                             check(vertex < vertices.size(), "Invalid LOD index");
                         for (uint32_t v = 0; v < vertices.size(); ++v)
                             if (v % 13 == 0 || v % 13 == 12 || v / 13 == 0 || v / 13 == 12)
                                 check(std::find(indices.begin(), indices.end(), v) != indices.end(),
                                       "Lost locked border");
                     });
    check(generated && emitted == 2, "Expected two simplifications of the grid");
    const auto unexpected = [](auto, auto, auto) { check(false, "Unexpected LOD output"); };
    check(GenerateLods(vertices, std::span(source.indices).first(3), false, unexpected).has_value(),
          "Small primitive rejected");
    check(!GenerateLods(vertices, {}, false, unexpected), "Empty LOD mesh accepted");

    MeshLods lods{{{123, 300, .01f}, {423, 150, .04f}}};
    check(SelectLod(lods, 0, 1000, 1) == 0 && SelectLod(lods, 9, 1000, 1) == 0 &&
              SelectLod(lods, 11, 1000, 1) == 1 && SelectLod(lods, 41, 1000, 1) == 2,
          "Incorrect LOD based on projected error");
    check(SelectLod(lods, 41, 2000, 1) == 1 && SelectLod(lods, 41, 1000, 0) == 0,
          "Resolution or pixel budget ignored");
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
