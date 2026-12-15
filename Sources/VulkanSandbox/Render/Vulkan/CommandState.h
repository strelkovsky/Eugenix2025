#pragma once

#include "Engine/Render/BindingCache.h"
#include <array>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // One recording of a primary command buffer. No state is inherited from the previous frame.
    class CommandState
    {
      public:
        Render::BindingStats stats;

        [[nodiscard]] constexpr bool pipeline(VkPipelineBindPoint point, VkPipeline handle)
        {
            if (point == VK_PIPELINE_BIND_POINT_GRAPHICS)
                return _graphics.Update(handle, stats.enabled, stats.pipeline);
            if (point == VK_PIPELINE_BIND_POINT_COMPUTE)
                return _compute.Update(handle, stats.enabled, stats.pipeline);

            ++stats.pipeline.issued;
            return true;
        }

        [[nodiscard]] constexpr bool vertex(uint32_t slot, VkBuffer handle, VkDeviceSize offset)
        {
            // Extra streams still bind normally if a future mesh uses more slots.
            if (slot >= _vertices.size())
            {
                ++stats.vertex.issued;
                return true;
            }
            return _vertices[slot].Update({handle, offset}, stats.enabled, stats.vertex);
        }

        [[nodiscard]] constexpr bool index(VkBuffer handle, VkDeviceSize offset, VkIndexType type)
        {
            return _index.Update({handle, offset, type}, stats.enabled, stats.index);
        }

      private:
        struct Vertex
        {
            VkBuffer handle;
            VkDeviceSize offset;
            constexpr bool operator==(const Vertex&) const = default;
        };
        struct Index
        {
            VkBuffer handle;
            VkDeviceSize offset;
            VkIndexType type;
            constexpr bool operator==(const Index&) const = default;
        };

        Render::BindingCache<VkPipeline> _graphics, _compute;
        std::array<Render::BindingCache<Vertex>, 4> _vertices;
        Render::BindingCache<Index> _index;
    };
} // namespace Eugenix::Vulkan
