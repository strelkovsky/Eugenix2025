#pragma once

#include "SceneRenderer.h"
#include "Engine/Assets/StaticGltf.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One upload per (image, transfer function, addressing mode). The same image
    // can provide both linear metallic/roughness and occlusion data.
    inline Result<> SceneRenderer::uploadGltf(RasterLesson& app, StaticScene& output,
                                             const Assets::Gltf::Scene& source, const mat4& root)
    {
        if (_materials != Materials::Gltf)
            return fail(ErrorKind::InvalidState, "glTF upload requires the glTF material pipeline");

        using Key = std::tuple<size_t, bool, bool>;
        std::map<Key, Texture*> cache;
        const auto texture = [&](const Assets::Gltf::Map& map, bool srgb) -> Result<Texture*>
        {
            const auto id = map.image.value_or(source.images.size());
            const Key key{id, srgb, map.repeat};
            if (const auto found = cache.find(key); found != cache.end())
                return found->second;

            Texture* result{};
            const auto format = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
            if (map.image)
            {
                const auto& image = source.images[id];
                EX_ASSIGN(result, app.pixels(image.width, image.height, format, image.pixels.get(), image.size(), true));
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
            EX_ASSIGN(target.albedo, texture(m.baseColor, true));
            EX_ASSIGN(target.normal, texture(m.normal, false));
            EX_ASSIGN(target.properties, texture(m.metallicRoughness, false));
            EX_ASSIGN(target.emission, texture(m.emission, true));
            EX_ASSIGN(target.occlusion, texture(m.occlusion, false));
            target.doubleSided = m.doubleSided;
            target.factors.baseColor = m.color;
            target.factors.emissionCutoff = vec4(m.emissive, m.cutoff);
            target.factors.surface = {m.roughness, m.metallic, m.normalScale, m.occlusionStrength};
            target.factors.flags = {uint32_t(m.doubleSided), uint32_t(m.normal.image.has_value()), uint32_t(m.blend), 0};
        }

        std::vector<SceneObject> objects;
        objects.reserve(source.instances.size());
        for (const auto& instance : source.instances)
        {
            objects.push_back({&source.meshes[instance.mesh], uint32_t(instance.material),
                               root * source.nodes[instance.node].world});
        }
        return upload(app, output, objects, std::move(materials));
    }
} // namespace Eugenix::Vulkan::Tutorial
