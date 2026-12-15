#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace Eugenix::Render
{
    enum class RenderLayer : uint8_t
    {
        Opaque,
        Transparent
    };

    // Resource IDs are local to the renderer submitting this pass.
    struct RenderItem
    {
        RenderLayer layer = RenderLayer::Opaque;
        uint32_t pipeline{};
        uint32_t material{};
        uint32_t mesh{};
        glm::mat4 model{1.0f};
        glm::vec4 color{1.0f};
        // Optional index into per-object data owned by the pass. It never affects ordering.
        uint32_t dataIndex{};
        // Opt out for compound draws or state not represented by the three IDs.
        bool batchable = true;
    };
} // namespace Eugenix::Render
