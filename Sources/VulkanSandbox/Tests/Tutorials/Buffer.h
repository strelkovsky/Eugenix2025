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
        Buffer(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, size_t bytes,
               VkBufferUsageFlags usage, const void* initial = nullptr)
            : Buffer(device, bytes)
        {
            if (!bytes)
                throw std::invalid_argument("Empty Vulkan buffer");
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = bytes;
            info.usage = usage;
            VkBuffer buffer{};
            check(vkCreateBuffer(device, &info, nullptr, &buffer));
            resource.buffer = buffer;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(device, resource.buffer, &requirements);
            resource.memory =
                allocateMemory(device, properties, requirements,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            check(vkBindBufferMemory(device, resource.buffer, resource.memory, 0));
            void* mappedData{};
            check(vkMapMemory(device, resource.memory, 0, bytes, 0, &mappedData));
            data = mappedData;
            if (initial)
                write(initial, bytes);
        }

        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;

        ~Buffer()
        {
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

        template <class T> std::span<T> mapped()
        {
            if (bytes % sizeof(T))
                throw std::invalid_argument("Buffer size is not a multiple of the element size");
            return {static_cast<T*>(data), bytes / sizeof(T)};
        }

        void write(const void* source, size_t length)
        {
            if (length > bytes)
                throw std::out_of_range("Buffer upload exceeds allocation");
            std::memcpy(data, source, length);
        }

        void bindVertex(VkCommandBuffer cmd, uint32_t binding = 0) const
        {
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, binding, 1, &resource.buffer, &offset);
        }

        void copyTo(VkCommandBuffer cmd, Buffer& destination) const
        {
            if (&destination == this || bytes > destination.bytes)
                throw std::invalid_argument("Invalid buffer copy");
            VkBufferCopy copy{0, 0, bytes};
            vkCmdCopyBuffer(cmd, handle(), destination.handle(), 1, &copy);
        }

      private:
        Buffer(VkDevice device, size_t bytes) : device(device), bytes(bytes) {}
        VkDevice device;
        size_t bytes;
        Vulkan::Buffer resource{};
        void* data{};
    };
} // namespace Eugenix::Vulkan::Tutorial
