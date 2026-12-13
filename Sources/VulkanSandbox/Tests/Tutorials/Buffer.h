#pragma once
#include "DeviceMemory.h"
#include <cstring>
#include <span>

namespace Eugenix::Vulkan::Tutorial
{
    // Host-coherent memory is accessed only after the previous submission has completed.
    class Buffer
    {
      public:
        Buffer() = default;
        Result<> init(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, size_t bytes,
                      VkBufferUsageFlags usage, const void* initial = nullptr)
        {
            if (this->device || !bytes)
                return fail(ErrorKind::Initialization, "Invalid buffer initialization");
            this->device = device;
            this->bytes = bytes;
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = bytes;
            info.usage = usage;
            VkBuffer buffer{};
            EX_TRY(checkResult(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer"));
            resource.buffer = buffer;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(device, resource.buffer, &requirements);
            EX_ASSIGN(resource.memory, allocateMemory(device, properties, requirements,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
            EX_TRY(checkResult(vkBindBufferMemory(device, resource.buffer, resource.memory, 0),
                               "vkBindBufferMemory"));
            void* mappedData{};
            EX_TRY(
                checkResult(vkMapMemory(device, resource.memory, 0, bytes, 0, &mappedData), "vkMapMemory"));
            data = mappedData;
            if (initial)
                EX_TRY(write(initial, bytes));
            return {};
        }

        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;

        ~Buffer()
        {
            if (!device)
                return;
            if (data)
                vkUnmapMemory(device, resource.memory);
            vkDestroyBuffer(device, resource.buffer, nullptr);
            vkFreeMemory(device, resource.memory, nullptr);
        }

        VkBuffer handle() const
        {
            return resource.buffer;
        }

        size_t size() const
        {
            return bytes;
        }

        VkDescriptorBufferInfo descriptor() const
        {
            return {resource.buffer, 0, bytes};
        }

        template <class T> Result<std::span<T>> mapped()
        {
            if (bytes % sizeof(T))
                return fail(ErrorKind::InvalidState, "Buffer size is not a multiple of the element size");
            return std::span<T>{static_cast<T*>(data), bytes / sizeof(T)};
        }

        Result<> write(const void* source, size_t length, size_t offset = 0)
        {
            if (!source || offset > bytes || length > bytes - offset)
                return fail(ErrorKind::InvalidState, "Buffer upload exceeds allocation");
            std::memcpy(static_cast<std::byte*>(data) + offset, source, length);
            return {};
        }

        void bindVertex(VkCommandBuffer cmd, uint32_t binding = 0) const
        {
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, binding, 1, &resource.buffer, &offset);
        }

        Result<> copyTo(VkCommandBuffer cmd, Buffer& destination) const
        {
            if (&destination == this || bytes > destination.bytes)
                return fail(ErrorKind::InvalidState, "Invalid buffer copy");
            VkBufferCopy copy{0, 0, bytes};
            vkCmdCopyBuffer(cmd, handle(), destination.handle(), 1, &copy);
            return {};
        }

      private:
        VkDevice device{};
        size_t bytes{};
        Vulkan::Buffer resource{};
        void* data{};
    };
} // namespace Eugenix::Vulkan::Tutorial
