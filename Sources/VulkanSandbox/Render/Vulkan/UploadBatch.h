#pragma once

#include "Texture.h"
#include <deque>

namespace Eugenix::Vulkan
{
    // Targets outlive recording. The submitting frame retains the staging buffers until its fence signals.
    class UploadBatch
    {
      public:
        Result<> add(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory, Texture& target,
                     const void* data, size_t size)
        {
            auto& item = _items.emplace_back();
            item.texture = &target;
            return item.source.init(device, memory, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data);
        }

        Result<> add(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory, Buffer& target,
                     const void* data)
        {
            auto& item = _items.emplace_back();
            item.buffer = &target;
            return item.source.init(device, memory, target.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data);
        }

        Result<> record(VkCommandBuffer cmd)
        {
            bool geometry = false;
            for (auto& item : _items)
            {
                if (item.texture)
                    EX_TRY(item.texture->upload(cmd, item.source));
                else
                {
                    EX_TRY(item.source.copyTo(cmd, *item.buffer));
                    geometry = true;
                }
            }
            if (geometry)
            {
                VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                // Uploaded geometry may also be consumed as storage by compute and mesh shaders.
                barrier.dstAccessMask = VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
                                        VK_ACCESS_SHADER_READ_BIT;
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Global, .srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT,
                                          .dstStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                          .srcAccess = barrier.srcAccessMask, .dstAccess = barrier.dstAccessMask,
                                          .origin = std::source_location::current()});
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                     0, 1, &barrier, 0, nullptr, 0, nullptr);
            }
            return {};
        }

        void swap(UploadBatch& other)
        {
            _items.swap(other._items);
        }

        void clear()
        {
            _items.clear();
        }

      private:
        struct Item
        {
            Buffer source;
            Buffer* buffer{};
            Texture* texture{};
        };
        std::deque<Item> _items;
    };
} // namespace Eugenix::Vulkan
