#pragma once

#include "Indirect.h"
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
        uint32_t parent, level, wasVisible{}, dataOffset{};
    };
    static_assert(sizeof(Meshlet) == 48 && offsetof(Meshlet, first) == 12 && offsetof(Meshlet, count) == 28 &&
                  offsetof(Meshlet, wasVisible) == 40);

    // Retain just the LOD0 topology for rebuilding ray structures from the benchmark panel.
    struct ClusterGeometry
    {
        struct Range
        {
            uint32_t first, group, vertexCount, triangleCount;
        };
        std::vector<Range> ranges;
        std::vector<uint32_t> remap;
        std::vector<uint8_t> indices;
    };

    struct MeshletData
    {
        static constexpr uint32_t maxVertices = 64, maxTriangles = 124, batchSize = 128;
        std::vector<Meshlet> clusters;
        std::vector<uint32_t> words;
        std::vector<CullGroup> groups;
        uint32_t batchCount{}, coneCount{}, singleSidedCones{};
        uint32_t shortCount{};
        size_t unpackedWords{};
        std::array<uint32_t, 3> levels{};

        // The task shader reads optional cone data immediately before the counts word.
        uint32_t packCone(const Material& material, const meshopt_Bounds& bounds)
        {
            if (material.foliage || material.glass)
                return 0;
            uint32_t flags = 1u << 19; // Eligible for the explicit single-sided experiment.
            if (!material.doubleSided)
                flags |= 1u << 18;
            if (!(bounds.cone_cutoff >= 0.f && bounds.cone_cutoff < 1.f))
                return flags;

            for (float v : bounds.cone_apex)
                words.push_back(std::bit_cast<uint32_t>(v));
            for (float v : bounds.cone_axis)
                words.push_back(std::bit_cast<uint32_t>(v));
            words.push_back(std::bit_cast<uint32_t>(bounds.cone_cutoff));
            ++coneCount;
            singleSidedCones += !material.doubleSided;
            return flags | (1u << 20);
        }

        Result<> build(std::span<const Assets::MeshVertex> vertices, std::span<const uint32_t> indices,
                       std::span<const Part> primitives, std::span<const Part> materials, bool packGeometry,
                       std::span<const Material> coneMaterials, bool compact, MeshletOrder order,
                       ClusterGeometry* rays = nullptr)
        {
            // Scan preserves triangle order. Rebase the temporary input so meshoptimizer only needs
            // a vertex lookup table for one primitive, even when the global buffer is large.
            std::vector<meshopt_Meshlet> descriptors;
            std::vector<uint32_t> local, remap;
            std::vector<unsigned char> triangles;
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

                        const auto source = indices.subspan(first, count);
                        const auto [low, high] = std::ranges::minmax(source);
                        if (high >= vertices.size())
                            return fail(ErrorKind::Asset, "Invalid Bistro meshlet vertex");

                        local.resize(count);
                        std::ranges::transform(source, local.begin(), [low](uint32_t v) { return v - low; });
                        remap.resize(count);
                        triangles.resize(count);
                        descriptors.resize(meshopt_buildMeshletsBound(count, maxVertices, maxTriangles));
                        const auto size = meshopt_buildMeshletsScan(
                            descriptors.data(), remap.data(), triangles.data(), local.data(), count,
                            high - low + 1, maxVertices, maxTriangles);
                        uint32_t consumed = 0;
                        for (const auto& m : std::span(descriptors).first(size))
                        {
                            const auto ids = std::span(remap).subspan(m.vertex_offset, m.vertex_count);
                            const auto bounds = Geometry::ComputeBounds(
                                ids, [&](uint32_t v) { return vertices[low + v].position; });
                            if (!bounds)
                                return fail(ErrorKind::Asset, "Invalid Bistro meshlet bounds");

                            // Validate that the original index range is exactly the meshlet, including
                            // winding.
                            const auto length = 3 * m.triangle_count;
                            for (uint32_t k = 0; k < length; ++k)
                            {
                                const auto vertex = triangles[m.triangle_offset + k];
                                if (vertex >= ids.size() || consumed + k >= count ||
                                    ids[vertex] != local[consumed + k])
                                    return fail(ErrorKind::Asset, "Bistro meshlet changed index order");
                            }
                            clusters.push_back({bounds->box.center, first + consumed, bounds->box.extents,
                                                length, i, level});
                            if (rays && level == 0)
                            {
                                if (first + consumed != rays->indices.size())
                                    return fail(ErrorKind::Asset, "Non-contiguous LOD0 cluster range");
                                rays->ranges.push_back(
                                    {first + consumed, material, m.vertex_count, m.triangle_count});
                                for (uint32_t id : ids)
                                    rays->remap.push_back(low + id);
                                const auto* begin = triangles.data() + m.triangle_offset;
                                rays->indices.insert(rays->indices.end(), begin, begin + length);
                            }
                            if (packGeometry)
                            {
                                // Reserve for the largest representation including the optional cone.
                                if (words.size() > UINT32_MAX - 8 - m.vertex_count - m.triangle_count)
                                    return fail(ErrorKind::Asset,
                                                "Bistro meshlet data exceeds 32-bit offsets");
                                const size_t beforeCone = words.size();
                                uint32_t header = m.vertex_count | (m.triangle_count << 8) | (level << 16);
                                if (!coneMaterials.empty())
                                {
                                    const auto cone = meshopt_computeMeshletBounds(
                                        ids.data(), triangles.data() + m.triangle_offset, m.triangle_count,
                                        &vertices[low].position.x, high - low + 1,
                                        sizeof(Assets::MeshVertex));
                                    header |= packCone(coneMaterials[group.material], cone);
                                }
                                unpackedWords +=
                                    words.size() - beforeCone + 1 + ids.size() + m.triangle_count;
                                const auto offset = uint32_t(words.size());
                                clusters.back().dataOffset = offset;
                                words.push_back(header);
                                // Keep indexed draws, ray primitive IDs and cone construction in scan order.
                                // Only the raster payload can reorder triangles and rotate their corners.
                                auto faces = std::span(triangles).subspan(m.triangle_offset, length);
                                if (appendMeshletPayload(words, ids, faces, low, compact, order))
                                {
                                    words[offset] |= shortReferences;
                                    ++shortCount;
                                }
                            }
                            consumed += length;
                        }
                        if (consumed != count)
                            return fail(ErrorKind::Asset, "Incomplete Bistro meshlet coverage");
                        levels[level] += uint32_t(size);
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
                groups.push_back({p.centerError1, p.extentsError2, {p.count.y, p.count.z, 0, 0}});
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
