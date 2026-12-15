#pragma once

#include "Packing.h"
#include "Engine/Assets/Assimp.h"
#include <meshoptimizer.h>
#include <cstddef>
#include <span>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class IndexFilter : uint32_t
    {
        Off,
        Exact,
        Position
    };

    struct IndexFilterStats
    {
        uint32_t degenerate{}, duplicates{}, affected{}, empty{};

        uint32_t removed() const
        {
            return degenerate + duplicates;
        }
    };

    // Operate on one validated Assimp triangle list, before reordering or rebasing.
    // meshoptimizer keeps the first matching triangle and preserves opposite winding.
    template <class Key>
    size_t filterTriangles(std::span<const Key> keys, size_t keyBytes, std::span<uint32_t> indices,
                           IndexFilterStats& stats, auto position)
    {
        // Coincident corners collapse even when their UVs or normals differ. Count
        // these separately so the remaining removals are duplicate oriented faces.
        size_t count = 0;
        for (size_t i = 0; i < indices.size(); i += 3)
        {
            const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
            const auto& p = position(keys[a]);
            const auto& q = position(keys[b]);
            const auto& r = position(keys[c]);
            if (p == q || p == r || q == r)
                continue;
            indices[count++] = a;
            indices[count++] = b;
            indices[count++] = c;
        }

        const size_t kept = count ? meshopt_filterIndexBuffer(indices.data(), indices.data(), count,
                                                              keys.data(), keys.size(), keyBytes, sizeof(Key))
                                  : 0;
        stats.degenerate += uint32_t((indices.size() - count) / 3);
        stats.duplicates += uint32_t((count - kept) / 3);
        stats.affected += kept != indices.size();
        stats.empty += kept == 0;
        return kept;
    }

    inline size_t filterIndices(std::span<const Assets::MeshVertex> vertices, std::span<uint32_t> indices,
                                IndexFilter mode, IndexFilterStats& stats, const VertexCodec* grid = nullptr)
    {
        if (mode == IndexFilter::Off || indices.empty())
            return indices.size();

        // Packed XYZ shares words with the normal flag. Compare just the three grid coordinates.
        if (mode == IndexFilter::Position && grid)
        {
            std::vector<glm::uvec3> keys;
            keys.reserve(vertices.size());
            for (const auto& v : vertices)
                keys.push_back(grid->positionKey(v.position));
            return filterTriangles<glm::uvec3>(keys, sizeof(glm::uvec3), indices, stats,
                                               [](const auto& key) { return key; });
        }

        using Vertex = Assets::MeshVertex;
        static_assert(offsetof(Vertex, position) == 0 && sizeof(Vertex) == 8 * sizeof(float));
        const size_t key = mode == IndexFilter::Position ? 3 * sizeof(float) : sizeof(Vertex);
        return filterTriangles(vertices, key, indices, stats, [](const auto& v) { return v.position; });
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
