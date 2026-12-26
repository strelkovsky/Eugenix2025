#pragma once

#include "RasterLesson.h"
#include "Render/Vulkan/RenderScene.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Geometry is borrowed only during upload. Textures and buffers live in the app's resource pools.
    struct SceneObject
    {
        const Geometry::MeshData* geometry{};
        uint32_t material{};
        mat4 transform{1.f};
    };

    struct StaticScene
    {
        Mesh mesh;
        std::vector<SceneMaterial> materials;
        std::vector<ScenePart> primitives, groups;

        RenderScene view() const
        {
            return {primitives, groups, materials};
        }

      private:
        friend class SceneRenderer;

        // Bake transforms once and keep each material's index ranges contiguous for both passes.
        Result<> build(std::span<const SceneObject> objects, Geometry::MeshData& data)
        {
            if (objects.empty())
                return fail(ErrorKind::Asset, "Static scene is empty");

            std::vector<const SceneObject*> sorted;
            for (const auto& object : objects)
            {
                if (!object.geometry || object.material >= materials.size() ||
                    !materials[object.material].albedo || !materials[object.material].normal)
                    return fail(ErrorKind::Asset, "Missing scene geometry or material");

                sorted.push_back(&object);
            }
            std::stable_sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b)
                             { return a->material < b->material; });

            for (const auto* object : sorted)
            {
                const auto& source = *object->geometry;
                if (source.vertices.empty() || source.indices.empty() || source.indices.size() % 3 ||
                    source.vertices.size() > UINT32_MAX - data.vertices.size() ||
                    source.indices.size() > UINT32_MAX - data.indices.size())
                    return fail(ErrorKind::Asset, "Invalid static triangle mesh");

                const auto base = uint32_t(data.vertices.size());
                const auto first = uint32_t(data.indices.size());
                const auto& transform = object->transform;
                const auto linear = mat3(transform);
                const auto det = determinant(linear);
                if (!std::isfinite(det) || det == 0.f)
                    return fail(ErrorKind::Asset, "Invalid scene transform");

                const auto normalMatrix = transpose(inverse(linear));
                for (auto vertex : source.vertices)
                {
                    vertex.position = vec3(transform * vec4(vertex.position, 1));
                    vertex.normal = normalize(normalMatrix * vertex.normal);
                    if (!std::isfinite(dot(vertex.normal, vertex.normal)))
                        return fail(ErrorKind::Asset, "Invalid scene normal");
                    data.vertices.push_back(vertex);
                }
                for (const auto index : source.indices)
                {
                    if (index >= source.vertices.size())
                        return fail(ErrorKind::Asset, "Invalid scene index");
                    data.indices.push_back(base + index);
                }
                if (det < 0.f)
                    for (size_t j = first; j < data.indices.size(); j += 3)
                        std::swap(data.indices[j], data.indices[j + 1]);

                const auto bounds = Geometry::ComputeBounds(std::span(data.vertices).subspan(base),
                                                            &Geometry::Vertex::position);
                if (!bounds)
                    return fail(ErrorKind::Asset, "Invalid scene bounds");

                const ScenePart part{object->material, first, uint32_t(source.indices.size()), bounds->box,
                                     uint32_t(primitives.size()), 1, {}, bounds->sphere};
                primitives.push_back(part);
                if (groups.empty() || groups.back().material != part.material)
                {
                    groups.push_back(part);
                    continue;
                }

                auto& group = groups.back();
                const auto merged = Geometry::MergeBounds({group.bounds, group.sphere}, *bounds);
                if (!merged)
                    return fail(ErrorKind::Asset, "Invalid material bounds");
                group.bounds = merged->box;
                group.sphere = merged->sphere;
                group.count += part.count;
                ++group.primitiveCount;
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
