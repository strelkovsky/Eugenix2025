#pragma once

#include "Lighting.h"
#include <cstddef>
#include <span>

namespace Eugenix::Sandbox::Scenes
{
    // std430, binding 2 in both APIs. A pass supplies the interpretation of the extra vec4.
    struct alignas(16) SceneInstance
    {
        glm::mat4 model;
        glm::vec4 attributes;
    };

    static_assert(offsetof(SceneInstance, attributes) == 64 && sizeof(SceneInstance) == 80);
    inline constexpr std::size_t instanceCapacity = 64;
    static_assert(pbrGridSide * pbrGridSide <= instanceCapacity);

    enum class InstanceLayout
    {
        Deferred,
        PBR
    };

    // Pack only complete compatible groups. A singleton or overflow uses the direct draw path.
    inline bool PackInstances(const auto& batch, InstanceLayout layout, std::span<SceneInstance> output)
    {
        if (batch.size() < 2 || batch.size() > output.size())
            return false;

        std::size_t index = 0;
        for (const auto& item : batch)
        {
            auto attributes = item.color;
            if (layout == InstanceLayout::PBR)
            {
                const auto& sphere = PBRGrid()[item.dataIndex];
                attributes = {sphere.metallic, sphere.roughness, 0, 0};
            }
            output[index++] = {item.model, attributes};
        }
        return true;
    }
} // namespace Eugenix::Sandbox::Scenes
