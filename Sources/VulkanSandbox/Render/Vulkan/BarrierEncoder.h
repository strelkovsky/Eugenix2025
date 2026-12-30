#pragma once

#include "ResourceEvents.h"
#include <span>

namespace Eugenix::Vulkan
{
    // One synchronization2 call and its inspector event always describe the same dependency.
    class BarrierEncoder
    {
      public:
        explicit BarrierEncoder(VkCommandBuffer cmd) : _cmd(cmd) {}

        void memory(VkPipelineStageFlags2 srcStage, VkAccessFlags2 src,
                    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dst,
                    std::source_location origin = std::source_location::current()) const
        {
            VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            barrier.srcStageMask = srcStage;
            barrier.srcAccessMask = src;
            barrier.dstStageMask = dstStage;
            barrier.dstAccessMask = dst;
            VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            info.memoryBarrierCount = 1;
            info.pMemoryBarriers = &barrier;
            submit(info, origin);
        }

        void buffers(std::span<const VkBufferMemoryBarrier2> barriers,
                     std::source_location origin = std::source_location::current()) const
        {
            if (barriers.empty())
                return;
            VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            info.bufferMemoryBarrierCount = uint32_t(barriers.size());
            info.pBufferMemoryBarriers = barriers.data();
            submit(info, origin);
        }

        void images(std::span<const VkImageMemoryBarrier2> barriers,
                    std::source_location origin = std::source_location::current(),
                    bool swapchain = false, bool handoff = false) const
        {
            if (barriers.empty())
                return;
            VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            if (handoff)
            {
                // A barrier on the new image alone cannot cover the previous occupant's writes.
                const auto& image = barriers.front();
                memory.srcStageMask = image.srcStageMask;
                memory.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                memory.dstStageMask = image.dstStageMask;
                memory.dstAccessMask = image.dstAccessMask;
                info.memoryBarrierCount = 1;
                info.pMemoryBarriers = &memory;
            }
            info.imageMemoryBarrierCount = uint32_t(barriers.size());
            info.pImageMemoryBarriers = barriers.data();
            submit(info, origin, swapchain);
        }

      private:
        void submit(const VkDependencyInfo& info, std::source_location origin, bool swapchain = false) const
        {
            ResourceEvents::barriers2(_cmd, info, origin, swapchain);
            vkCmdPipelineBarrier2(_cmd, &info);
        }

        VkCommandBuffer _cmd;
    };
} // namespace Eugenix::Vulkan
