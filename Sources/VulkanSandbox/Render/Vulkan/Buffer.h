#pragma once
#include "DeviceInfo.h"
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
        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;
        ~Buffer();

        Status init(const VulkanDeviceInfo& vk, size_t bytes, VkBufferUsageFlags usage,
                      const void* initial = nullptr, BufferMemory placement = BufferMemory::HostCoherent,
                      std::source_location origin = std::source_location::current())
        {
            return initialize(vk.device, vk.memory, bytes, usage, initial, placement, origin,
                              vk.enabled.apiVersion >= VK_API_VERSION_1_1);
        }

        Status init(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, size_t bytes,
                      VkBufferUsageFlags usage, const void* initial = nullptr,
                      BufferMemory placement = BufferMemory::HostCoherent,
                      std::source_location origin = std::source_location::current())
        {
            return initialize(device, properties, bytes, usage, initial, placement, origin, false);
        }

        VkDeviceSize allocationBytes() const { return _allocation.size(); }
        VkDeviceSize bindingBytes() const { return _bindingBytes; }

        void swap(Buffer& other) noexcept
        {
            std::swap(device, other.device);
            std::swap(bytes, other.bytes);
            std::swap(buffer, other.buffer);
            _allocation.swap(other._allocation);
            std::swap(_bindingBytes, other._bindingBytes);
            std::swap(data, other.data);
            std::swap(_usage, other._usage);
        }

        VkDevice deviceHandle() const { return device; }
        VkBufferUsageFlags usage() const { return _usage; }

        VkBuffer handle() const
        {
            return buffer;
        }

        VkDeviceAddress address() const
        {
            if (!buffer || !(_usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT))
                return 0;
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

        Status write(const void* source, size_t length, size_t offset = 0)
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

        Status copyTo(VkCommandBuffer cmd, Buffer& destination) const
        {
            return copyTo(cmd, destination, {0, 0, bytes});
        }

        Status copyTo(VkCommandBuffer cmd, Buffer& destination, VkBufferCopy copy) const
        {
            if (!cmd || !buffer || device != destination.device || &destination == this || !copy.size ||
                !(usage() & VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
                !(destination.usage() & VK_BUFFER_USAGE_TRANSFER_DST_BIT) ||
                copy.srcOffset > bytes || copy.size > bytes - copy.srcOffset ||
                copy.dstOffset > destination.bytes || copy.size > destination.bytes - copy.dstOffset)
                return fail(ErrorKind::InvalidState, "Invalid buffer copy");
            ResourceEvents::copy(cmd, handle(), destination.handle(), copy);
            vkCmdCopyBuffer(cmd, handle(), destination.handle(), 1, &copy);
            return {};
        }

      private:
        friend class TransientBufferPool;
        Status initialize(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                            size_t bytes, VkBufferUsageFlags usage, const void* initial,
                            BufferMemory placement, std::source_location origin, bool extended);
        Result<ResourceRequirements> create(VkDevice device, size_t bytes, VkBufferUsageFlags usage, bool extended);
        Status bind(const DeviceAllocation& allocation, const VkMemoryRequirements& requirements, VkDeviceSize offset);

        VkDevice device{};
        size_t bytes{};
        VkBufferUsageFlags _usage{};
        VkBuffer buffer{};
        DeviceAllocation _allocation;
        VkDeviceSize _bindingBytes{};
        void* data{};
    };
} // namespace Eugenix::Vulkan
