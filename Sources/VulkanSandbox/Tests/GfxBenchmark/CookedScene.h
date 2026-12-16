#pragma once

#include "Meshlets.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct CookOptions
    {
        Geometry::MeshOptimization optimization;
        IndexFilter filter;
        Geometry::LodErrorMode lodError;
        MeshletOrder meshletOrder;
        MeshletBuild meshletBuild;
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
                if (!std::isfinite(glm::dot(glm::abs(v.normal), vec3(1.f))) || !std::isfinite(v.uv.x) ||
                    !std::isfinite(v.uv.y))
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

        Result<> cook(const fs::path& directory, const CookOptions& options)
        {
            model.optimization = options.optimization;
            model.filter = options.filter;
            EX_TRY(read(directory, model, options.packVertices, options.lodError));
            triangles = uint32_t(model.indices.size() / 3);
            EX_TRY(packLods(model));
            if (options.packVertices)
                EX_TRY(quantize());

            std::span<const Material> coneMaterials;
            if (options.taskShader)
                coneMaterials = model.materials;
            EX_TRY(meshlets.build(model.vertices, model.indices, model.primitives, model.groups,
                                  options.meshShader, coneMaterials, options.packMeshlets,
                                  options.meshletOrder, options.meshletBuild,
                                  options.clusters ? &clusters : nullptr));
            if (options.packVertices)
                std::vector<Assets::MeshVertex>().swap(model.vertices);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
