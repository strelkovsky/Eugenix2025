#pragma once

#include "Engine/Assets/Assimp.h"
#include <meshoptimizer.h>
#include <algorithm>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class MeshletBuild : uint32_t
    {
        // Serialized in the geometry cache key starting at bit 11.
        Scan = 0,
        Spatial = 1,
        Raster = 2,
        Hybrid = 3
    };

    constexpr const char* meshletBuildName(MeshletBuild mode)
    {
        switch (mode)
        {
        case MeshletBuild::Scan:
            return "scan";
        case MeshletBuild::Spatial:
            return "spatial";
        case MeshletBuild::Raster:
            return "raster";
        case MeshletBuild::Hybrid:
            return "hybrid";
        }
        return "unknown";
    }

    constexpr MeshletBuild buildForLevel(MeshletBuild mode, uint32_t level, uint32_t rayLevel)
    {
        if (mode == MeshletBuild::Hybrid)
            return level == rayLevel ? MeshletBuild::Spatial : MeshletBuild::Raster;
        return mode;
    }

    // Reuse scratch storage across primitives. Each call owns exactly one LOD index range.
    struct MeshletBuilder
    {
        static constexpr uint32_t maxVertices = 64, defaultTriangles = 124, niagaraTriangles = 96;
        static constexpr float fillWeight = .5f;
        static constexpr float coneWeight = .25f;

        explicit MeshletBuilder(uint32_t limit = defaultTriangles) : maxTriangles(limit)
        {
        }

        const uint32_t maxTriangles;
        std::vector<meshopt_Meshlet> descriptors;
        std::vector<uint32_t> remap;
        std::vector<unsigned char> triangles;
        uint32_t base{}, vertexCount{};

        [[nodiscard]] std::expected<void, const char*> split(
            std::span<const Assets::MeshVertex> vertices, std::span<uint32_t> indices, MeshletBuild mode)
        {
            if (maxTriangles != defaultTriangles && maxTriangles != niagaraTriangles)
                return std::unexpected("Unsupported Bistro meshlet size");
            if (mode == MeshletBuild::Hybrid)
                return std::unexpected("Missing Bistro meshlet LOD selection");
            if (indices.empty() || indices.size() % 3 || indices.size() > UINT32_MAX)
                return std::unexpected("Invalid Bistro meshlet index count");

            // Rebase the temporary input to bound the vertex lookup table by this primitive.
            const auto [low, high] = std::ranges::minmax(indices);
            if (high >= vertices.size() || high == UINT32_MAX)
                return std::unexpected("Invalid Bistro meshlet vertex");
            base = low;
            vertexCount = high - low + 1;
            const size_t count = indices.size();
            local.resize(count);
            std::ranges::transform(indices, local.begin(), [low](uint32_t v) { return v - low; });
            remap.resize(count);
            triangles.resize(count);

            // The spatial bound uses the minimum split target, even on a short final cluster.
            const bool spatial = mode == MeshletBuild::Spatial;
            const auto minTriangles = maxTriangles / 4;
            const auto bound = meshopt_buildMeshletsBound(count, maxVertices,
                                                          spatial ? minTriangles : maxTriangles);
            descriptors.resize(bound);
            size_t size;
            if (spatial)
                size = meshopt_buildMeshletsSpatial(
                    descriptors.data(), remap.data(), triangles.data(), local.data(), count,
                    &vertices[base].position.x, vertexCount, sizeof(Assets::MeshVertex),
                    maxVertices, minTriangles, maxTriangles, fillWeight);
            else if (mode == MeshletBuild::Raster)
                size = meshopt_buildMeshlets(
                    descriptors.data(), remap.data(), triangles.data(), local.data(), count,
                    &vertices[base].position.x, vertexCount, sizeof(Assets::MeshVertex),
                    maxVertices, maxTriangles, coneWeight);
            else
                size = meshopt_buildMeshletsScan(descriptors.data(), remap.data(), triangles.data(),
                                                 local.data(), count, vertexCount, maxVertices, maxTriangles);
            descriptors.resize(size);

            // Indexed draws, CLAS hit UVs and the OMM bake must agree on every triangle and corner.
            // Expand reordered clusters into the same range before the optional payload optimization.
            size_t cursor = 0;
            for (const auto& m : descriptors)
            {
                const size_t length = 3 * m.triangle_count;
                if (!m.vertex_count || !m.triangle_count || m.vertex_count > maxVertices ||
                    m.triangle_count > maxTriangles || cursor + length > count ||
                    size_t(m.vertex_offset) + m.vertex_count > count || m.triangle_offset + length > count)
                    return std::unexpected("Invalid Bistro meshlet descriptor");
                for (size_t i = 0; i < length; ++i)
                {
                    const auto id = triangles[m.triangle_offset + i];
                    if (id >= m.vertex_count || remap[m.vertex_offset + id] >= vertexCount)
                        return std::unexpected("Invalid Bistro meshlet reference");
                    const auto vertex = remap[m.vertex_offset + id];
                    if (mode != MeshletBuild::Scan)
                        indices[cursor] = base + vertex;
                    else if (vertex != local[cursor])
                        return std::unexpected("Bistro meshlet changed index order");
                    ++cursor;
                }
            }
            if (cursor != count)
                return std::unexpected("Incomplete Bistro meshlet coverage");
            return {};
        }

      private:
        std::vector<uint32_t> local;
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
