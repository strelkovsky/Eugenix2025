#pragma once

#include "Buffer.h"

namespace Eugenix::Vulkan
{
    struct DynamicUniformSlice
    {
        VkDescriptorBufferInfo descriptor{};
        uint32_t dynamicOffset{};
    };

    struct DynamicUniformStats
    {
        uint32_t capacity{}, alignment{};
        uint32_t writes{}, dataBytes{}, paddingBytes{};

        uint32_t usedBytes() const
        {
            return dataBytes + paddingBytes;
        }
    };

    // Tracks one linear allocation per draw or dispatch. Only the start of a block is aligned.
    class DynamicUniformLayout
    {
      public:
        Result<> init(const VkPhysicalDeviceLimits& limits, VkDeviceSize capacity)
        {
            const auto alignment = limits.minUniformBufferOffsetAlignment;
            if (!capacity || capacity > UINT32_MAX || !alignment || alignment > UINT32_MAX ||
                !limits.maxUniformBufferRange)
                return fail(ErrorKind::Initialization, "Invalid dynamic uniform buffer limits");

            _maxRange = limits.maxUniformBufferRange;
            _stats = {uint32_t(capacity), uint32_t(alignment)};
            return {};
        }

        void reset()
        {
            _stats = {_stats.capacity, _stats.alignment};
        }

        [[nodiscard]] Result<uint32_t> allocate(size_t bytes)
        {
            if (!bytes || bytes > _maxRange)
                return fail(ErrorKind::InvalidState, "Invalid dynamic uniform block size");

            // Use 64-bit arithmetic until both the offset and the end fit the buffer.
            const VkDeviceSize used = _stats.usedBytes();
            const auto alignment = _stats.alignment;
            const auto offset = (used + alignment - 1) / alignment * alignment;
            if (offset + bytes > _stats.capacity)
                return fail(ErrorKind::InvalidState, "Dynamic uniform buffer is full");

            ++_stats.writes;
            _stats.dataBytes += uint32_t(bytes);
            _stats.paddingBytes += uint32_t(offset - used);
            return uint32_t(offset);
        }

        const DynamicUniformStats& stats() const
        {
            return _stats;
        }

      private:
        uint32_t _maxRange{};
        DynamicUniformStats _stats;
    };

    // One persistently mapped buffer per frame slot. Reset only after its fence has signaled.
    class DynamicUniformBuffer
    {
      public:
        Result<> init(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory,
                      const VkPhysicalDeviceLimits& limits, VkDeviceSize capacity, bool addressable = false)
        {
            DynamicUniformLayout layout;
            EX_TRY(layout.init(limits, capacity));
            EX_TRY(_buffer.init(device, memory, size_t(capacity), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                    (addressable ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0)));
            _layout = layout;
            return {};
        }

        bool initialized() const
        {
            return _layout.stats().capacity != 0;
        }

        void reset()
        {
            _layout.reset();
        }

        [[nodiscard]] Result<DynamicUniformSlice> write(const void* data, size_t bytes)
        {
            if (!data)
                return fail(ErrorKind::InvalidState, "Missing dynamic uniform data");

            auto next = _layout;
            uint32_t offset{};
            EX_ASSIGN(offset, next.allocate(bytes));
            EX_TRY(_buffer.write(data, bytes, offset));
            _layout = next;

            // The descriptor stays reusable when only the dynamic offset changes.
            return DynamicUniformSlice{{_buffer.handle(), 0, bytes}, offset};
        }

        const Buffer& buffer() const { return _buffer; }

        const DynamicUniformStats& stats() const
        {
            return _layout.stats();
        }

      private:
        Buffer _buffer;
        DynamicUniformLayout _layout;
    };
} // namespace Eugenix::Vulkan
