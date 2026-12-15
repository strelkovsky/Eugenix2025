#pragma once

#include <cstddef>
#include <vector>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan::Tutorial
{
    // One fixed layout for set 0. Store resolved handles, never pointers to rotating resources.
    struct DescriptorKey
    {
        VkDescriptorBufferInfo buffers[6]{}; // bindings 0..4, then camera at 14
        VkDescriptorImageInfo images[12]{};  // bindings 5..12, then four entries at 13

        constexpr bool operator==(const DescriptorKey& other) const
        {
            // Compare fields rather than padding in Vulkan structures.
            for (unsigned i = 0; i < 6; ++i)
            {
                const auto& a = buffers[i];
                const auto& b = other.buffers[i];
                if (a.buffer != b.buffer || a.offset != b.offset || a.range != b.range)
                    return false;
            }
            for (unsigned i = 0; i < 12; ++i)
            {
                const auto& a = images[i];
                const auto& b = other.images[i];
                if (a.imageView != b.imageView || a.sampler != b.sampler || a.imageLayout != b.imageLayout)
                    return false;
            }
            return true;
        }
    };

    // Entries borrow descriptor sets from the current recording's pool.
    class DescriptorCache
    {
      public:
        void reset()
        {
            _entries.clear();
            _graphics = {};
            _compute = {};
        }

        VkDescriptorSet find(const DescriptorKey& key) const
        {
            // Few distinct materials per pass. Check the most recently created set first.
            for (std::size_t i = _entries.size(); i > 0; --i)
                if (_entries[i - 1].key == key)
                    return _entries[i - 1].set;
            return VK_NULL_HANDLE;
        }

        void insert(const DescriptorKey& key, VkDescriptorSet set)
        {
            _entries.push_back({key, set});
        }

        // Dynamic offsets are command state, not part of the descriptor set.
        [[nodiscard]] bool bind(VkPipelineBindPoint point, VkDescriptorSet set, uint32_t offset)
        {
            auto& current = point == VK_PIPELINE_BIND_POINT_GRAPHICS ? _graphics : _compute;
            if (current.set == set && current.offset == offset)
                return false;
            current = {set, offset};
            return true;
        }

      private:
        struct Entry
        {
            DescriptorKey key;
            VkDescriptorSet set;
        };

        struct BoundSet
        {
            VkDescriptorSet set{};
            uint32_t offset{};
        };

        std::vector<Entry> _entries;
        BoundSet _graphics, _compute;
    };
} // namespace Eugenix::Vulkan::Tutorial
