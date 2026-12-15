#pragma once

#include "CookedScene.h"
#include <charconv>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One KHR geometry per contiguous run. Multiple runs may share a texture slot.
    struct RayRange
    {
        uint32_t first, count, group;
    };

    struct RayLod
    {
        std::vector<RayRange> ranges;
        std::array<uint32_t, 3> levels{};
        uint32_t triangles{};
        float budget = .003f;
        bool adaptive{};

        double saved(uint32_t original) const
        {
            return original ? 100. * (1. - double(triangles) / original) : 0.;
        }

        // Assimp has already applied the node transforms. Use world error even for
        // off-screen casters, so the static BLAS stays valid throughout the flight.
        uint32_t select(const Part& part, const Material& material) const
        {
            if (adaptive && !material.foliage && !material.glass)
            {
                for (uint32_t i = uint32_t(part.lods.size()); i > 0; --i)
                {
                    const auto& lod = part.lods[i - 1];
                    if (lod.count && lod.error >= 0.f && lod.error <= budget)
                        return i;
                }
            }
            return 0;
        }

        Result<> prepare(CookedScene& scene)
        {
            const auto mode = environment("EUGENIX_BISTRO_RT_LOD");
            if (!mode.empty() && mode != "auto" && mode != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_RT_LOD must be auto or off");
            adaptive = mode == "auto";
            const auto error = environment("EUGENIX_BISTRO_RT_LOD_ERROR");
            if (!error.empty())
            {
                const auto end = error.data() + error.size();
                const auto result = std::from_chars(error.data(), end, budget);
                if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(budget) || budget <= 0.f)
                    return fail(ErrorKind::Initialization,
                                "EUGENIX_BISTRO_RT_LOD_ERROR must be finite and positive");
            }

            const auto& model = scene.model;
            std::vector<uint8_t> selected(model.primitives.size());
            for (uint32_t i = 0; i < model.groups.size(); ++i)
            {
                const auto& group = model.groups[i];
                for (uint32_t j = group.primitiveStart; j < group.primitiveStart + group.primitiveCount; ++j)
                {
                    const auto& part = model.primitives[j];
                    const auto level = select(part, model.materials[group.material]);
                    const auto first = level ? part.lods[level - 1].first : part.first;
                    const auto count = level ? part.lods[level - 1].count : part.count;
                    if (!count || count % 3 || count > part.count ||
                        size_t(first) + count > model.indices.size())
                        return fail(ErrorKind::Asset, "Invalid Bistro ray LOD range");

                    selected[j] = uint8_t(level);
                    ++levels[level];
                    triangles += count / 3;
                    if (!ranges.empty() && ranges.back().group == i &&
                        ranges.back().first + ranges.back().count == first)
                        ranges.back().count += count;
                    else
                        ranges.push_back({first, count, i});
                }
            }

            if ((levels[1] || levels[2]) && !scene.clusters.ranges.empty())
                EX_TRY(repack(scene, selected));
            std::printf("Bistro RT LOD %s | error %.6g | %u / %u / %u primitives | %u -> %u triangles | "
                        "%.2f%% saved | %zu ranges\n",
                        adaptive ? "auto" : "off", adaptive ? budget : 0.f, levels[0], levels[1], levels[2],
                        scene.triangles, triangles, saved(scene.triangles), ranges.size());
            return {};
        }

      private:
        // The disk cache keeps the reference LOD0 topology. Reuse the raster meshlet
        // boundaries and reconstruct only the local 8-bit indices of selected levels.
        Result<> repack(CookedScene& scene, std::span<const uint8_t> selected) const
        {
            const auto& model = scene.model;
            auto& dst = scene.clusters;
            dst.ranges.clear();
            dst.indices.clear();
            dst.remap.clear();
            std::vector<uint8_t> local(scene.packed.empty() ? model.vertices.size() : scene.packed.size(),
                                       UINT8_MAX);
            size_t run = 0;
            uint32_t consumed = 0;
            for (const auto& m : scene.meshlets.clusters)
            {
                const auto part = m.parent - scene.meshlets.batchCount;
                if (part >= selected.size())
                    return fail(ErrorKind::Asset, "Invalid Bistro ray meshlet parent");
                if (m.level != selected[part])
                    continue;
                if (run >= ranges.size() || m.first != ranges[run].first + consumed || !m.count ||
                    m.count % 3 || m.count > 3 * MeshletData::maxTriangles ||
                    m.count > ranges[run].count - consumed)
                    return fail(ErrorKind::Asset, "Invalid Bistro ray meshlet coverage");

                const auto base = dst.remap.size();
                const auto ids = std::span(model.indices).subspan(m.first, m.count);
                for (uint32_t id : ids)
                {
                    if (id >= local.size())
                        return fail(ErrorKind::Asset, "Invalid Bistro ray meshlet vertex");
                    if (local[id] == UINT8_MAX)
                    {
                        if (dst.remap.size() - base >= MeshletData::maxVertices)
                            return fail(ErrorKind::Asset, "Too many Bistro ray meshlet vertices");
                        local[id] = uint8_t(dst.remap.size() - base);
                        dst.remap.push_back(id);
                    }
                    dst.indices.push_back(local[id]);
                }
                for (size_t i = base; i < dst.remap.size(); ++i)
                    local[dst.remap[i]] = UINT8_MAX;
                dst.ranges.push_back(
                    {m.first, ranges[run].group, uint32_t(dst.remap.size() - base), m.count / 3});
                consumed += m.count;
                if (consumed == ranges[run].count)
                {
                    ++run;
                    consumed = 0;
                }
            }
            if (run != ranges.size())
                return fail(ErrorKind::Asset, "Incomplete Bistro ray meshlet coverage");
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
