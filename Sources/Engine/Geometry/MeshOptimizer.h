#pragma once

#include <meshoptimizer.h>
#include <cstdint>
#include <expected>
#include <span>
#include <type_traits>

namespace Eugenix::Geometry
{
    enum class MeshOptimization
    {
        Disabled,
        VertexCache,
        CacheAndFetch
    };

    // Accumulate totals across primitives. Small and large draws should not have equal weight.
    struct MeshTraffic
    {
        uint64_t vertices{}, triangles{}, transformed{}, fetchedBytes{};

        double acmr() const
        {
            return triangles ? double(transformed) / double(triangles) : 0.;
        }

        void analyze(std::span<const uint32_t> indices, size_t count, size_t stride)
        {
            // Fixed simulator parameters, not hardware counters from the rendering device.
            const auto cache = meshopt_analyzeVertexCache(indices.data(), indices.size(), count, 16, 0, 0);
            const auto fetch = meshopt_analyzeVertexFetch(indices.data(), indices.size(), count, stride);
            vertices += count;
            triangles += indices.size() / 3;
            transformed += cache.vertices_transformed;
            fetchedBytes += fetch.bytes_fetched;
        }
    };

    struct MeshOptimizationStats
    {
        MeshTraffic before, after;
    };

    // Optimize one opaque triangle list with local indices and an interleaved vertex stream.
    // The returned count is the valid vertex prefix. Fetch optimization can drop unused vertices.
    template <class Vertex>
    [[nodiscard]] std::expected<size_t, const char*> OptimizeMesh(
        std::span<Vertex> vertices, std::span<uint32_t> indices,
        MeshOptimization mode = MeshOptimization::CacheAndFetch, MeshOptimizationStats* stats = nullptr)
    {
        static_assert(std::is_trivially_copyable_v<Vertex>);
        static_assert(sizeof(Vertex) <= 256 && sizeof(Vertex) % 4 == 0);

        if (vertices.empty() || vertices.size() > UINT32_MAX || indices.empty() ||
            indices.size() > UINT32_MAX || indices.size() % 3 != 0)
            return std::unexpected("Invalid triangle list size");
        for (const auto index : indices)
            if (index >= vertices.size())
                return std::unexpected("Mesh index out of bounds");

        if (stats)
            stats->before.analyze(indices, vertices.size(), sizeof(Vertex));

        size_t used = vertices.size();
        if (mode != MeshOptimization::Disabled)
            meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), vertices.size());

        // Reorder all attributes together, after the triangle order is final.
        if (mode == MeshOptimization::CacheAndFetch)
            used = meshopt_optimizeVertexFetch(vertices.data(), indices.data(), indices.size(),
                                               vertices.data(), vertices.size(), sizeof(Vertex));

        if (stats)
            stats->after.analyze(indices, used, sizeof(Vertex));
        return used;
    }
} // namespace Eugenix::Geometry
