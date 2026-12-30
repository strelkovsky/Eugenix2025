#include "UploadBatch.h"

#include <utility>

namespace Eugenix::Vulkan
{
    Status StagingPool::acquire(const VulkanDeviceInfo& vk, Buffer& buffer, size_t capacity)
    {
        if (capacity <= large)
        {
            auto& free = capacity == small ? _small : _large;
            for (auto& page : free)
                if (page.handle() && page.deviceHandle() == vk.device)
                {
                    buffer.swap(page);
                    _stats.cachedBytes -= capacity;
                    ++_stats.reused;
                    return {};
                }
        }
        EX_TRY(buffer.init(vk, capacity, VK_BUFFER_USAGE_TRANSFER_SRC_BIT));
        ++_stats.allocations;
        return {};
    }

    void StagingPool::recycle(Buffer& buffer)
    {
        if (buffer.size() > large)
            return;
        auto& free = buffer.size() == small ? _small : _large;
        for (auto& page : free)
            if (!page.handle())
            {
                _stats.cachedBytes += buffer.size();
                page.swap(buffer);
                return;
            }
    }

    void StagingPool::reset()
    {
        for (auto& page : _small)
            Buffer{}.swap(page);
        for (auto& page : _large)
            Buffer{}.swap(page);
        _stats = {};
    }

    Status UploadBatch::add(const VulkanDeviceInfo& vk, StagingPool& pool, Texture& target,
                            const void* data, size_t size)
    {
        EX_TRY(target.validateUpload(vk.device, size));
        return stage(vk, pool, nullptr, &target, data, size);
    }

    Status UploadBatch::add(const VulkanDeviceInfo& vk, StagingPool& pool, Buffer& target, const void* data)
    {
        if (!target.handle() || target.deviceHandle() != vk.device || !(target.usage() & VK_BUFFER_USAGE_TRANSFER_DST_BIT))
            return fail(ErrorKind::InvalidState, "Buffer upload requires a transfer destination on this device");
        return stage(vk, pool, &target, nullptr, data, target.size());
    }

    Status UploadBatch::stage(const VulkanDeviceInfo& vk, StagingPool& pool, Buffer* buffer, Texture* texture,
                              const void* data, size_t size)
    {
        if (!data || !size)
            return fail(ErrorKind::InvalidState, "Missing upload data");

        // All supported texels and BC blocks divide 16. The normal page cursor is bounded by 'large'.
        Page* page = _current;
        size_t offset = page ? (page->used + 15) & ~size_t(15) : 0;
        if (!page || size > page->source.size() - offset)
        {
            const bool dedicated = size > StagingPool::large;
            const size_t capacity = dedicated ? size : !page && size <= StagingPool::small ?
                                    StagingPool::small : StagingPool::large;
            page = &_pages.emplace_back();
            auto status = pool.acquire(vk, page->source, capacity);
            if (!status)
            {
                _pages.pop_back();
                return status;
            }
            // A large standalone upload must not displace a partially filled shared page.
            if (!dedicated)
                _current = page;
            offset = 0;
        }

        EX_TRY(page->source.write(data, size, offset));
        page->used = offset + size;
        _items.push_back({&page->source, offset, size, buffer, texture});
        ++pool._stats.requests;
        pool._stats.bytes += size;
        return {};
    }

    Status UploadBatch::record(VkCommandBuffer cmd)
    {
        bool geometry = false;
        for (const auto& item : _items)
        {
            if (item.texture)
                EX_TRY(item.texture->upload(cmd, *item.source, item.offset, item.bytes));
            else
            {
                EX_TRY(item.source->copyTo(cmd, *item.buffer, {item.offset, 0, item.bytes}));
                geometry = true;
            }
        }
        if (geometry)
        {
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
                                    VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                                    VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
            ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Global, .srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      .dstStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      .srcAccess = barrier.srcAccessMask, .dstAccess = barrier.dstAccessMask,
                                      .origin = std::source_location::current()});
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                 0, 1, &barrier, 0, nullptr, 0, nullptr);
        }
        _items.clear();
        return {};
    }

    void UploadBatch::swap(UploadBatch& other)
    {
        _pages.swap(other._pages);
        std::swap(_current, other._current);
        _items.swap(other._items);
    }

    void UploadBatch::retire(StagingPool& pool)
    {
        for (auto& page : _pages)
            pool.recycle(page.source);
        clear();
    }

    void UploadBatch::clear()
    {
        _items.clear();
        _current = nullptr;
        _pages.clear();
    }
} // namespace Eugenix::Vulkan
