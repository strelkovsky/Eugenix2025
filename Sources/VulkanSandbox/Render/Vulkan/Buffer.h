#pragma once
#include "DeviceMemory.h"
#include "ResourceEvents.h"
#include <cstring>
#include <span>

namespace Eugenix::Vulkan
{
    enum class BufferMemory
    {
        HostCoherent,
        HostCoherentDeviceLocal,
        DeviceLocal
    };
    class Buffer
    {
      public:
        Buffer() = default;
        Result<> init(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, size_t bytes,
                      VkBufferUsageFlags usage, const void* initial = nullptr,
                      BufferMemory placement = BufferMemory::HostCoherent,
                      std::source_location origin = std::source_location::current())
        {
            if (this->device || !bytes || (initial && placement == BufferMemory::DeviceLocal))
                return fail(ErrorKind::Initialization, "Invalid buffer initialization");
            this->device = device;
            this->bytes = bytes;
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = bytes;
            // The inspector reads a page even when the original data is device-local.
            info.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            _usage = usage;
            VkBuffer buffer{};
            EX_TRY(checkResult(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer"));
            this->buffer = buffer;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(device, buffer, &requirements);
            VkMemoryPropertyFlags flags = 0;
            if (placement != BufferMemory::HostCoherent)
                flags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            if (placement != BufferMemory::DeviceLocal)
                flags |= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            const VkMemoryAllocateFlags allocationFlags =
                usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT : 0;
            const Memory::Resource resource{.kind = Memory::classify(usage), .buffer = buffer, .usage = usage, .origin = origin};
            EX_ASSIGN(memory, allocateMemory(device, properties, requirements, flags, resource, allocationFlags));
            EX_TRY(checkResult(vkBindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory"));
            if (placement == BufferMemory::DeviceLocal)
                return {};
            void* mappedData{};
            EX_TRY(checkResult(vkMapMemory(device, memory, 0, bytes, 0, &mappedData), "vkMapMemory"));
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
                vkUnmapMemory(device, memory);
            vkDestroyBuffer(device, buffer, nullptr);
            freeMemory(device, memory);
        }

        void swap(Buffer& other) noexcept
        {
            std::swap(device, other.device);
            std::swap(bytes, other.bytes);
            std::swap(buffer, other.buffer);
            std::swap(memory, other.memory);
            std::swap(data, other.data);
            std::swap(_usage, other._usage);
        }

        VkBufferUsageFlags usage() const { return _usage; }

        VkBuffer handle() const
        {
            return buffer;
        }

        VkDeviceAddress address() const
        {
            VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
            info.buffer = buffer;
            return vkGetBufferDeviceAddress(device, &info);
        }

        size_t size() const
        {
            return bytes;
        }

        VkDescriptorBufferInfo descriptor() const
        {
            return {buffer, 0, bytes};
        }

        template <class T> Result<std::span<T>> mapped()
        {
            if (!data || bytes % sizeof(T))
                return fail(ErrorKind::InvalidState, "Invalid buffer mapping");
            return std::span<T>{static_cast<T*>(data), bytes / sizeof(T)};
        }

        Result<> write(const void* source, size_t length, size_t offset = 0)
        {
            if (!data || !source || offset > bytes || length > bytes - offset)
                return fail(ErrorKind::InvalidState, "Buffer upload exceeds allocation");
            std::memcpy(static_cast<std::byte*>(data) + offset, source, length);
            return {};
        }

        void bindVertex(VkCommandBuffer cmd, uint32_t binding = 0) const
        {
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, binding, 1, &buffer, &offset);
        }

        Result<> copyTo(VkCommandBuffer cmd, Buffer& destination) const
        {
            if (&destination == this || bytes > destination.bytes)
                return fail(ErrorKind::InvalidState, "Invalid buffer copy");
            VkBufferCopy copy{0, 0, bytes};
            ResourceEvents::copy(cmd, handle(), destination.handle(), copy);
            vkCmdCopyBuffer(cmd, handle(), destination.handle(), 1, &copy);
            return {};
        }

      private:
        friend class TransientBufferPool;
        VkDevice device{};
        size_t bytes{};
        VkBufferUsageFlags _usage{};
        VkBuffer buffer{};
        VkDeviceMemory memory{};
        void* data{};
    };
} // namespace Eugenix::Vulkan
