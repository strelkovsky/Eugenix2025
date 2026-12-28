#pragma once

#include "SceneRenderer.h"
#include "Engine/Assets/StaticGltf.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One upload per (image, encoding, addressing mode). The same image
    // can provide both linear metallic/roughness and occlusion data.
    inline Result<> SceneRenderer::uploadGltf(RasterLesson& app, InstancedScene& output,
                                             const Assets::Gltf::Scene& source, const mat4& root)
    {
        enum class Encoding { Linear, SRGB, Normal };
        using Key = std::tuple<size_t, Encoding, bool>;
        std::map<Key, Texture*> cache;
        const auto texture = [&](const Assets::Gltf::Map& map, Encoding encoding) -> Result<Texture*>
        {
            const auto id = map.image.value_or(source.images.size());
            if (!map.image && encoding == Encoding::Normal)
                encoding = Encoding::Linear; // Share the white fallback.
            const Key key{id, encoding, map.repeat};
            if (const auto found = cache.find(key); found != cache.end())
                return found->second;

            Texture* result{};
            const auto format = encoding == Encoding::SRGB ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
            if (map.image)
            {
                const auto& image = source.images[id];
                const auto* pixels = image.pixels.get();
                std::vector<uint8_t> normal;
                if (encoding == Encoding::Normal)
                {
                    // glTF ignores normal alpha. Store |N.xy|² so the ordinary
                    // linear mip chain preserves its mean as well as mean N.xy.
                    if (image.channels != 4)
                        return fail(ErrorKind::Asset, "Expected RGBA glTF normals");
                    normal.assign(pixels, pixels + image.size());
                    for (size_t i = 0; i < normal.size(); i += 4)
                    {
                        const int x = 2 * normal[i] - 255;
                        const int y = 2 * normal[i + 1] - 255;
                        normal[i + 3] = uint8_t(std::min(255, (x * x + y * y + 127) / 255));
                    }
                    pixels = normal.data();
                }
                EX_ASSIGN(result, app.pixels(image.width, image.height, format, pixels, image.size(), true));
            }
            else
            {
                // Missing maps contribute the multiplicative identity. Normals are bypassed in GLSL.
                constexpr uint32_t white = 0xffffffffu;
                EX_ASSIGN(result, app.pixels(1, 1, format, &white, sizeof(white), false));
            }
            result->repeat = map.repeat;
            cache.emplace(key, result);
            return result;
        };

        std::vector<SceneMaterial> materials;
        for (const auto& m : source.materials)
        {
            auto& target = materials.emplace_back();
            EX_ASSIGN(target.albedo, texture(m.baseColor, Encoding::SRGB));
            EX_ASSIGN(target.normal, texture(m.normal, Encoding::Normal));
            EX_ASSIGN(target.properties, texture(m.metallicRoughness, Encoding::Linear));
            EX_ASSIGN(target.emission, texture(m.emission, Encoding::SRGB));
            EX_ASSIGN(target.occlusion, texture(m.occlusion, Encoding::Linear));
            target.doubleSided = m.doubleSided;
            target.factors.baseColor = m.color;
            target.factors.emissionCutoff = vec4(m.emissive, m.cutoff);
            target.factors.surface = {m.roughness, m.metallic, m.normalScale, m.occlusionStrength};
            target.factors.flags = {uint32_t(m.doubleSided), uint32_t(m.normal.image.has_value()), uint32_t(m.blend), 0};
        }

        InstancedScene scene;
        scene.materials = std::move(materials);
        if (!scene.graph.add("Scene", std::nullopt, root))
            return fail(ErrorKind::Asset, "Could not create glTF root");
        for (const auto& node : source.nodes)
        {
            const size_t parent = node.parent ? *node.parent + 1 : 0;
            if (!scene.graph.add(node.name, parent, node.local))
                return fail(ErrorKind::Asset, "Invalid glTF parent");
        }

        // Pack each mesh exactly once. Its vertex positions, normals and bounds stay in local space.
        Geometry::MeshData data;
        for (const auto& mesh : source.meshes)
        {
            if (mesh.indices.empty() || mesh.indices.size() % 3 ||
                mesh.vertices.size() > UINT32_MAX - data.vertices.size() ||
                mesh.indices.size() > UINT32_MAX - data.indices.size())
                return fail(ErrorKind::Asset, "Invalid glTF geometry size");
            const auto bounds = mesh.Bounds();
            if (!bounds)
                return fail(ErrorKind::Asset, "Invalid glTF mesh bounds");

            const auto base = uint32_t(data.vertices.size());
            scene.ranges.push_back({uint32_t(data.indices.size()), uint32_t(mesh.indices.size()), bounds->box});
            for (const auto& vertex : mesh.vertices)
            {
                const auto n2 = dot(vertex.normal, vertex.normal);
                if (!std::isfinite(n2) || n2 <= 0.f)
                    return fail(ErrorKind::Asset, "Invalid glTF vertex normal");
            }
            data.vertices.insert(data.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
            for (auto index : mesh.indices)
            {
                if (index >= mesh.vertices.size())
                    return fail(ErrorKind::Asset, "Invalid glTF index");
                data.indices.push_back(base + index);
            }

            // All levels share the original vertices. Preserve LOD0 for shadows, transparency and CPU draws.
            auto& lods = scene.ranges.back().lods;
            bool overflow = false;
            const auto generated = Geometry::GenerateLods(
                std::span(mesh.vertices), mesh.indices, true,
                [&](size_t i, std::span<const uint32_t> indices, float error)
                {
                    if (indices.size() > UINT32_MAX - data.indices.size())
                    {
                        overflow = true;
                        return;
                    }
                    lods[i] = {uint32_t(data.indices.size()), uint32_t(indices.size()), error};
                    scene.lodIndexCount += uint32_t(indices.size());
                    for (auto index : indices)
                        data.indices.push_back(base + index);
                },
                Geometry::LodErrorMode::Clamped, Geometry::LodGeneration::Progressive);
            if (!generated)
                return fail(ErrorKind::Asset, generated.error());
            if (overflow)
                return fail(ErrorKind::Asset, "glTF LOD index buffer exceeds 32-bit addressing");
        }
        for (const auto& instance : source.instances)
        {
            if (instance.node >= source.nodes.size() || instance.mesh >= scene.ranges.size() ||
                instance.material >= scene.materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF instance");
            scene.objects.push_back({instance.node + 1, uint32_t(instance.mesh), uint32_t(instance.material)});
        }

        scene.vertexCount = uint32_t(data.vertices.size());
        EX_TRY(app.uploadGeometry(data, Geometry::VertexFormat::Textured, scene.mesh, scene.indexCount));
        output = std::move(scene);
        return {};
    }
} // namespace Eugenix::Vulkan::Tutorial
