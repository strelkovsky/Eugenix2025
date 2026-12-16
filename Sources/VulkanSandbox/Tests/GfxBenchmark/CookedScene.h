#pragma once

#include "Meshlets.h"
#include <charconv>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct RayLodPolicy
    {
        float budget = .003f;
        bool adaptive{};

        Result<> configure()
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
            return {};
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
    };

    struct LodWeightProfile
    {
        const char* name;
        Geometry::LodWeights weights;
        uint32_t cacheKey;
    };

    // Keep the original key at zero. The two controls isolate the changes made by Niagara.
    inline constexpr std::array lodWeightProfiles{
        LodWeightProfile{"default", {}, 0},
        LodWeightProfile{"no_uv", {.1f, 0.f}, 1},
        LodWeightProfile{"unit", {1.f, 1.f}, 2},
        LodWeightProfile{"niagara", {1.f, 0.f}, 3},
    };

    struct CookOptions
    {
        Geometry::MeshOptimization optimization;
        IndexFilter filter;
        VertexRemap remap;
        Geometry::LodErrorMode lodError;
        Geometry::LodGeneration lodGeneration;
        LodWeightProfile lodProfile;
        MeshletOrder meshletOrder;
        MeshletBuild meshletBuild;
        uint32_t maxTriangles;
        RayLodPolicy rayLod;
        ConeLayout cones;
        bool packVertices, packMeshlets, meshShader, taskShader, clusters;
    };

    // Everything here precedes GPU allocation. Neither texture formats nor the active
    // drawing and lighting paths influence this representation.
    struct CookedScene
    {
        Model model;
        std::vector<glm::uvec4> packed;
        vec3 positionStep{1.f};
        float maxError{};
        uint32_t triangles{};
        MeshletData meshlets;
        ClusterGeometry clusters;

        // Transient. Recompute from the cached LOD errors on a hit, without changing the file layout.
        std::vector<uint8_t> rayLevels;

        void selectRayLevels(const RayLodPolicy& policy)
        {
            rayLevels.resize(model.primitives.size());
            for (size_t i = 0; i < rayLevels.size(); ++i)
            {
                const auto& part = model.primitives[i];
                rayLevels[i] = uint8_t(policy.select(part, model.materials[part.material]));
            }
        }

        Result<> quantize()
        {
            if (!model.grid)
            {
                vec3 maxAbs(0.f);
                for (const auto& v : model.vertices)
                    maxAbs = glm::max(maxAbs, glm::abs(v.position));
                model.grid.emplace(maxAbs);
            }
            const auto& codec = *model.grid;
            positionStep = codec.step;
            packed.reserve(model.vertices.size());
            for (auto& v : model.vertices)
            {
                if (!validAttributes(v))
                    return fail(ErrorKind::Asset, "Non-finite Bistro vertex attribute");
                const auto bits = codec.encode(v.position, v.normal, v.uv);
                packed.push_back(bits);
                const auto position = codec.position(bits);
                maxError = std::max(maxError, glm::length(position - v.position));
                v.position = position;
            }

            // Refit every culling level to the decoded geometry. Meshlet bounds and task
            // cones are built later from these same positions, including simplified LODs.
            for (auto* parts : {&model.primitives, &model.groups})
            {
                for (auto& part : *parts)
                {
                    const auto ids = std::span(model.indices).subspan(part.first, part.count);
                    const auto bounds = Geometry::ComputeBounds(ids, [&](uint32_t id)
                                                                { return model.vertices[id].position; });
                    if (!bounds)
                        return fail(ErrorKind::Asset, "Invalid compressed Bistro bounds");
                    part.bounds = bounds->box;
                }
            }
            return {};
        }

        Result<> fitSpheres(std::span<Part> parts)
        {
            // Use each referenced LOD0 vertex once, regardless of triangle valence.
            // Filtered meshes can retain unused vertices when fetch optimization is off.
            std::vector<uint8_t> seen(model.vertices.size());
            std::vector<uint32_t> ids;
            for (auto& part : parts)
            {
                ids.clear();
                for (auto id : std::span(model.indices).subspan(part.first, part.count))
                {
                    if (!seen[id])
                    {
                        seen[id] = 1;
                        ids.push_back(id);
                    }
                }
                const auto sphere = Geometry::ComputeCentroidSphere(
                    ids, [&](uint32_t id) { return model.vertices[id].position; });
                if (!sphere)
                    return fail(ErrorKind::Asset, "Invalid Bistro bounding sphere");
                part.sphere = *sphere;
                for (auto id : ids)
                    seen[id] = 0;
            }
            return {};
        }

        Result<> cook(const fs::path& directory, const CookOptions& options)
        {
            model.optimization = options.optimization;
            model.filter = options.filter;
            model.remap = options.remap;
            model.lodGeneration = options.lodGeneration;
            model.lodWeights = options.lodProfile.weights;
            EX_TRY(read(directory, model, options.packVertices, options.lodError));
            triangles = uint32_t(model.indices.size() / 3);
            EX_TRY(packLods(model));
            if (options.packVertices)
                EX_TRY(quantize());

            // Quantization replaces CPU positions with the actual GPU positions.
            EX_TRY(fitSpheres(model.primitives));
            EX_TRY(fitSpheres(model.groups));
            selectRayLevels(options.rayLod);
            std::span<const Material> coneMaterials;
            if (options.taskShader)
                coneMaterials = model.materials;
            EX_TRY(meshlets.build(model.vertices, model.indices, model.primitives, model.groups,
                                  options.meshShader, coneMaterials, options.cones, options.packMeshlets,
                                  options.meshletOrder, options.meshletBuild, options.maxTriangles, rayLevels,
                                  options.clusters ? &clusters : nullptr));
            if (options.packVertices)
                std::vector<Assets::MeshVertex>().swap(model.vertices);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
