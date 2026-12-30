#pragma once

#include "Texture.h"

#include <array>
#include <deque>
#include <vector>

namespace Eugenix::Vulkan
{
    struct UploadStats
    {
        uint64_t requests{}, bytes{}, allocations{}, reused{}, cachedBytes{};
    };

    // Free mapped pages only. Recording and submitted batches own their pages exclusively.
    class StagingPool
    {
      public:
        static constexpr size_t small = 64 * 1024;
        static constexpr size_t large = 2 * 1024 * 1024;
        static constexpr size_t perSize = 2;

        const UploadStats& stats() const { return _stats; }
        void reset();

      private:
        friend class UploadBatch;
        Status acquire(const VulkanDeviceInfo& vk, Buffer& buffer, size_t capacity);
        void recycle(Buffer& buffer);

        std::array<Buffer, perSize> _small, _large;
        UploadStats _stats;
    };

    class UploadBatch
    {
      public:
        UploadBatch() = default;
        UploadBatch(const UploadBatch&) = delete;
        UploadBatch& operator=(const UploadBatch&) = delete;

        // Source bytes are copied immediately. Targets must remain valid until GPU completion.
        Status add(const VulkanDeviceInfo& vk, StagingPool& pool, Texture& target, const void* data, size_t size);
        Status add(const VulkanDeviceInfo& vk, StagingPool& pool, Buffer& target, const void* data);
        Status record(VkCommandBuffer cmd);
        void swap(UploadBatch& other);
        // Only after the owning fence has signaled, or for a batch never submitted.
        void retire(StagingPool& pool);
        void clear();

      private:
        struct Page
        {
            Buffer source;
            size_t used{};
        };
        struct Item
        {
            const Buffer* source{};
            size_t offset{}, bytes{};
            Buffer* buffer{};
            Texture* texture{};
        };

        Status stage(const VulkanDeviceInfo& vk, StagingPool& pool, Buffer* buffer, Texture* texture,
                     const void* data, size_t size);

        std::deque<Page> _pages;
        Page* _current{};
        std::vector<Item> _items;
    };
} // namespace Eugenix::Vulkan
