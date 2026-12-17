#pragma once

#include "Indirect.h"
#include "MeshletBuilder.h"
#include "Packing.h"
#include <meshoptimizer.h>
#include <bit>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // Match the MESHLETS storage layout of BistroCull.comp.
    struct alignas(16) Meshlet
    {
        vec3 center;
        uint32_t first;
        vec3 extents;
        uint32_t count;
        uint32_t parent, level; // Inline history uses the high bit of level. Packed history ignores it.
        float radius;
        uint32_t dataOffset{};
    };
    static_assert(sizeof(Meshlet) == 48 && offsetof(Meshlet, first) == 12 && offsetof(Meshlet, count) == 28 &&
                  offsetof(Meshlet, level) == 36 && offsetof(Meshlet, radius) == 40);

    // Retain just the LOD0 topology for rebuilding ray structures from the benchmark panel.
    struct ClusterGeometry
    {
        struct Range
        {
            uint32_t first, group, vertexCount, triangleCount;
        };
        uint32_t maxTriangles = MeshletBuilder::defaultTriangles;
        std::vector<Range> ranges;
        std::vector<uint32_t> remap;
        std::vector<uint8_t> indices;
    };

    struct MeshletData
    {
        static constexpr uint32_t maxVertices = MeshletBuilder::maxVertices;
        static constexpr uint32_t batchSize = 128;
        // BistroCull.comp reuses the unused sphere of each batch as four visibility words.
        static_assert(batchSize == 8 * sizeof(CullGroup::sphere));
        std::vector<Meshlet> clusters;
        std::vector<uint32_t> words;
        std::vector<CullGroup> groups;
        uint32_t batchCount{}, coneCount{}, singleSidedCones{};
        uint32_t shortCount{};
        size_t unpackedWords{};
        std::array<uint32_t, 3> levels{};

        struct HybridStats
        {
            uint32_t spatial{}, raster{};
            std::array<uint32_t, 3> levels{};
        };

        HybridStats hybridStats(std::span<const uint8_t> rayLevels) const
        {
            HybridStats stats;
            for (const auto& cluster : clusters)
            {
                const auto rayLevel = rayLevels[cluster.parent - batchCount];
                if (buildForLevel(MeshletBuild::Hybrid, cluster.level, rayLevel) == MeshletBuild::Spatial)
                {
                    ++stats.spatial;
                    ++stats.levels[cluster.level];
                }
                else
                    ++stats.raster;
            }
            return stats;
        }

        struct Lod0Stats
        {
            double area{}, trianglesPerMeshlet{};
            uint64_t vertexRefs{};
            uint32_t peakTriangles{}, atLimit{};
        };

        // Read the cooked representation so cache hits and fresh imports report the same totals.
        Lod0Stats lod0Stats(uint32_t maxTriangles) const
        {
            Lod0Stats stats;
            uint64_t triangles = 0;
            for (const auto& cluster : clusters)
            {
                if (cluster.level != 0)
                    continue;
                const auto count = cluster.count / 3;
                triangles += count;
                stats.peakTriangles = std::max(stats.peakTriangles, count);
                stats.atLimit += count == maxTriangles;
                const auto& e = cluster.extents;
                stats.area += 8. * (double(e.x) * e.y + double(e.y) * e.z + double(e.z) * e.x);
                // Each local vertex contributes once per meshlet, regardless of reference packing.
                if (!words.empty())
                    stats.vertexRefs += words[cluster.dataOffset] & 255u;
            }
            if (levels[0])
                stats.trianglesPerMeshlet = double(triangles) / levels[0];
            return stats;
        }

        // The task shader reads optional cone data immediately before the counts word.
        uint32_t packCone(const Material& material, const meshopt_Bounds& bounds, ConeLayout layout)
        {
            if (material.foliage || material.glass)
                return 0;
            uint32_t flags = 1u << 19; // Eligible for the explicit single-sided experiment.
            if (!material.doubleSided)
                flags |= 1u << 18;
            const auto cone = appendCone(words, bounds, layout);
            if (!cone)
                return flags;
            ++coneCount;
            singleSidedCones += !material.doubleSided;
            return flags | cone;
        }

        Result<> build(std::span<const Assets::MeshVertex> vertices, std::span<uint32_t> indices,
                       std::span<const Part> primitives, std::span<const Part> materials, bool packGeometry,
                       std::span<const Material> coneMaterials, ConeLayout cones, bool compact, MeshletOrder order,
                       MeshletBuild mode, uint32_t maxTriangles, std::span<const uint8_t> rayLevels,
                       ClusterGeometry* rays = nullptr)
        {
            if (rayLevels.size() != primitives.size())
                return fail(ErrorKind::Asset, "Missing Bistro ray LODs");

            MeshletBuilder builder(maxTriangles);
            for (uint32_t material = 0; material < materials.size(); ++material)
            {
                const auto& group = materials[material];
                const auto start = uint32_t(clusters.size());
                for (uint32_t i = group.primitiveStart; i < group.primitiveStart + group.primitiveCount; ++i)
                {
                    const auto part = describePrimitive(primitives[i]);
                    for (uint32_t level = 0; level < levels.size(); ++level)
                    {
                        const auto count = part.count[level];
                        if (!count)
                            continue;
                        const auto first = part.first[level];
                        if (count % 3 || size_t(first) + count > indices.size())
                            return fail(ErrorKind::Asset, "Invalid Bistro meshlet index range");

                        const auto algorithm = buildForLevel(mode, level, rayLevels[i]);
                        const auto split = builder.split(vertices, indices.subspan(first, count), algorithm);
                        if (!split)
                            return fail(ErrorKind::Asset, split.error());

                        const auto low = builder.base;
                        uint32_t consumed = 0;
                        for (const auto& m : builder.descriptors)
                        {
                            const auto ids = std::span(builder.remap).subspan(m.vertex_offset, m.vertex_count);
                            const auto length = 3 * m.triangle_count;
                            auto faces = std::span(builder.triangles).subspan(m.triangle_offset, length);
                            const auto bounds = Geometry::ComputeBounds(
                                ids, [&](uint32_t v) { return vertices[low + v].position; });
                            if (!bounds)
                                return fail(ErrorKind::Asset, "Invalid Bistro meshlet bounds");

                            clusters.push_back({bounds->box.center, first + consumed, bounds->box.extents,
                                                length, i, level, bounds->sphere.radius});
                            if (rays && level == 0)
                            {
                                if (first + consumed != rays->indices.size())
                                    return fail(ErrorKind::Asset, "Non-contiguous LOD0 cluster range");
                                rays->ranges.push_back(
                                    {first + consumed, material, m.vertex_count, m.triangle_count});
                                for (uint32_t id : ids)
                                    rays->remap.push_back(low + id);
                                rays->indices.insert(rays->indices.end(), faces.begin(), faces.end());
                            }
                            if (packGeometry)
                            {
                                // Reserve for the largest representation including the optional cone.
                                if (words.size() > UINT32_MAX - 1 - cones.words() - m.vertex_count - m.triangle_count)
                                    return fail(ErrorKind::Asset,
                                                "Bistro meshlet data exceeds 32-bit offsets");
                                uint32_t header = m.vertex_count | (m.triangle_count << 8) | (level << 16);
                                if (!coneMaterials.empty())
                                {
                                    const auto cone = meshopt_computeMeshletBounds(
                                        ids.data(), faces.data(), m.triangle_count,
                                        &vertices[low].position.x, builder.vertexCount,
                                        sizeof(Assets::MeshVertex));
                                    header |= packCone(coneMaterials[group.material], cone, cones);
                                }
                                // The baseline always uses float cones and absolute vertex references.
                                const auto prefix = (header & hasCone) ? cones.floatWords() : 0u;
                                unpackedWords += prefix + 1 + ids.size() + m.triangle_count;
                                const auto offset = uint32_t(words.size());
                                clusters.back().dataOffset = offset;
                                words.push_back(header);
                                // Further local reordering only affects the mesh shader payload.
                                if (appendMeshletPayload(words, ids, faces, low, compact, order))
                                {
                                    words[offset] |= shortReferences;
                                    ++shortCount;
                                }
                            }
                            consumed += length;
                        }
                        levels[level] += uint32_t(builder.descriptors.size());
                    }
                }
                // Independent bounded batches prevent a large material from serializing all its work.
                const auto end = uint32_t(clusters.size());
                for (auto base = start; base < end; base += batchSize)
                    groups.push_back({{}, {}, {base, std::min(end - base, batchSize), material, 0}});
            }

            // A single SSBO holds the batch table followed by the parent LOD data.
            batchCount = uint32_t(groups.size());
            for (auto& m : clusters)
                m.parent += batchCount;
            for (const auto& part : primitives)
            {
                const auto p = describePrimitive(part);
                groups.push_back({p.centerError1, p.extentsError2, {p.count.y, p.count.z, 0, 0}, p.sphere});
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
