#include "MeshletBuilder.h"

#include <array>
#include <cstdio>

namespace
{
    using namespace Eugenix::Vulkan::Tutorial::Bistro;
    using Vertex = Eugenix::Assets::MeshVertex;

    // Compare ordered corners and multiplicity, including repeated and degenerate faces.
    auto faces(std::span<const uint32_t> indices)
    {
        std::vector<std::array<uint32_t, 3>> result;
        for (size_t i = 0; i < indices.size(); i += 3)
            result.push_back({indices[i], indices[i + 1], indices[i + 2]});
        std::ranges::sort(result);
        return result;
    }

    bool verify(const MeshletBuilder& builder, std::span<const uint32_t> indices)
    {
        size_t cursor = 0;
        for (const auto& m : builder.descriptors)
        {
            if (!m.vertex_count || !m.triangle_count || m.vertex_count > builder.maxVertices ||
                m.triangle_count > builder.maxTriangles)
                return false;
            for (size_t i = 0; i < 3 * m.triangle_count; ++i)
            {
                const auto local = builder.triangles[m.triangle_offset + i];
                if (local >= m.vertex_count || cursor == indices.size() ||
                    builder.base + builder.remap[m.vertex_offset + local] != indices[cursor++])
                    return false;
            }
        }
        return cursor == indices.size();
    }
} // namespace

int main()
{
    // Interleave two distant surfaces and leave an unused prefix in the global vertex buffer.
    constexpr uint32_t base = 13;
    std::vector<Vertex> vertices(base);
    std::vector<uint32_t> source;
    for (uint32_t i = 0; i < 80; ++i)
    {
        for (float x : {0.f, 1000.f})
        {
            const auto v = uint32_t(vertices.size());
            const float y = float(i);
            vertices.push_back({{x, y, 0}});
            vertices.push_back({{x + 1, y, 0}});
            vertices.push_back({{x, y, 1}});
            source.insert(source.end(), {v, v + 1, v + 2});
        }
    }
    source.insert(source.end(), {base, base + 1, base + 2, base, base + 2, base + 1, base, base, base + 1});

    MeshletBuilder builder;
    for (auto mode : {MeshletBuild::Scan, MeshletBuild::Spatial})
    {
        auto buffer = source;
        buffer.insert(buffer.begin(), UINT32_MAX);
        buffer.push_back(UINT32_MAX);
        auto range = std::span(buffer).subspan(1, source.size());
        if (!builder.split(vertices, range, mode) || !verify(builder, range) || builder.base != base ||
            buffer.front() != UINT32_MAX || buffer.back() != UINT32_MAX || faces(source) != faces(range))
            return 1;
        const bool same = std::ranges::equal(source, range);
        if (same != (mode == MeshletBuild::Scan))
            return 1;

        size_t mixed = 0;
        for (const auto& m : builder.descriptors)
        {
            bool left = false, right = false;
            for (auto id : std::span(builder.remap).subspan(m.vertex_offset, m.vertex_count))
            {
                const float x = vertices[builder.base + id].position.x;
                left |= x < 500;
                right |= x >= 500;
            }
            mixed += left && right;
        }
        std::printf("Bistro %s | %zu clusters | %zu mixed\n",
                    mode == MeshletBuild::Scan ? "scan" : "spatial", builder.descriptors.size(), mixed);
        if ((mixed != 0) != (mode == MeshletBuild::Scan))
            return 1;
    }

    // Reusing the scratch arrays must not expose stale clusters for a short LOD.
    std::array<uint32_t, 3> tiny{base, base + 1, base + 2};
    if (!builder.split(vertices, tiny, MeshletBuild::Spatial) || builder.descriptors.size() != 1 ||
        !verify(builder, tiny))
        return 1;
    tiny.back() = uint32_t(vertices.size());
    if (builder.split(vertices, tiny, MeshletBuild::Spatial) ||
        builder.split(vertices, std::span(tiny).first(2), MeshletBuild::Scan) ||
        builder.split(vertices, {}, MeshletBuild::Spatial))
        return 1;
    return 0;
}
