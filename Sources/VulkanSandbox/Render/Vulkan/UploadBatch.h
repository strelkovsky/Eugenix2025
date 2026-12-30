#pragma once

#include "Texture.h"
#include <deque>

namespace Eugenix::Vulkan
{
    // Targets outlive recording. The submitting frame retains the staging buffers until its fence signals.
    class UploadBatch
    {
      public:
        Result<> add(const VulkanDeviceInfo& vk, Texture& target, const void* data, size_t size)
        {
            if (!target.handle())
                return fail(ErrorKind::InvalidState, "Missing texture upload target");
            return stage(vk, nullptr, &target, data, size);
        }

        Result<> add(const VulkanDeviceInfo& vk, Buffer& target, const void* data)
        {
            if (!(target.usage() & VK_BUFFER_USAGE_TRANSFER_DST_BIT))
                return fail(ErrorKind::InvalidState, "Buffer upload requires transfer destination usage");
            return stage(vk, &target, nullptr, data, target.size());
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
        Result<> stage(const VulkanDeviceInfo& vk, Buffer* buffer, Texture* texture, const void* data, size_t size)
        {
            if (!data || !size)
                return fail(ErrorKind::InvalidState, "Missing upload data");

            auto& item = _items.emplace_back();
            auto status = item.source.init(vk, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data);
            if (!status)
            {
                _items.pop_back();
                return status;
            }
            item.buffer = buffer;
            item.texture = texture;
            return {};
        }

        std::deque<Item> _items;
    };
} // namespace Eugenix::Vulkan
