#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan::Tutorial
{
    // One fixed layout for set 0. Store resolved handles, never pointers to rotating resources.
    struct DescriptorKey
    {
        VkDescriptorBufferInfo buffers[6]{}; // bindings 0..4, then camera at 14
        VkDescriptorImageInfo images[15]{};  // 5..12, four at 13, glTF depth and terrain at 15..17

        constexpr bool operator==(const DescriptorKey& other) const
        {
            const auto& a = buffers[0];
            const auto& b = other.buffers[0];
            return a.buffer == b.buffer && a.offset == b.offset && a.range == b.range && sameResources(other);
        }

        constexpr bool sameResources(const DescriptorKey& other) const
        {
            // Compare fields rather than padding in Vulkan structures.
            for (unsigned i = 1; i < 6; ++i)
            {
                const auto& a = buffers[i];
                const auto& b = other.buffers[i];
                if (a.buffer != b.buffer || a.offset != b.offset || a.range != b.range)
                    return false;
            }
            for (unsigned i = 0; i < std::size(images); ++i)
            {
                const auto& a = images[i];
                const auto& b = other.images[i];
                if (a.imageView != b.imageView || a.sampler != b.sampler || a.imageLayout != b.imageLayout)
                    return false;
            }
            return true;
        }
    };

    // Each frame slot owns an independent partition of the heap. Binding 0 follows draw order,
    // the other descriptors follow the resources even when culling changes draw order.
    class PersistentDescriptorCache
    {
      public:
        using Samplers = std::array<uint32_t, 8>;

        struct Match
        {
            uint32_t row{};
            bool resources{}, uniform{};
            Samplers* samplers{};
        };

        explicit PersistentDescriptorCache(uint32_t capacity)
            : entries(capacity), uniforms(capacity), pinned(capacity)
        {
        }

        // Called only after this slot's fence. Other frame slots may still be in flight.
        void begin()
        {
            std::fill(pinned.begin(), pinned.end(), false);
        }

        void invalidate()
        {
            for (auto& entry : entries)
                entry.valid = false;
            std::fill(uniforms.begin(), uniforms.end(), VkDescriptorBufferInfo{});
        }

        Match resolve(const DescriptorKey& key, uint32_t draw, uint32_t dynamicOffset)
        {
            auto uniform = key.buffers[0];
            uniform.offset += dynamicOffset;
            auto& previous = uniforms[draw];
            const bool same = uniform.buffer == previous.buffer && uniform.offset == previous.offset &&
                              uniform.range == previous.range;
            if (!same)
                previous = uniform;

            const auto capacity = uint32_t(entries.size());
            uint32_t row = bucket(key) % capacity;
            uint32_t available = capacity;
            // Never replace a row already referenced by this command buffer. The caller limits
            // binds to capacity, so at least one row is still free on every miss.
            // Look up to four slots ahead for a previous match before evicting an unused row.
            constexpr uint32_t probes = 4;
            for (uint32_t i = 0; i < capacity; ++i)
            {
                auto& entry = entries[row];
                if (entry.valid && entry.key.sameResources(key))
                {
                    pinned[row] = true;
                    return {row, true, same, &entry.samplers};
                }
                if (!pinned[row] && available == capacity)
                    available = row;
                if (available != capacity && (!entry.valid || i + 1 >= probes))
                    break;
                if (++row == capacity)
                    row = 0;
            }

            auto& entry = entries[available];
            pinned[available] = true;
            entry.valid = true;
            entry.key = key;
            entry.samplers = {};
            return {available, false, same, &entry.samplers};
        }

      private:
        // Hash handles for placement only. Equality checks layouts, sampler, view (including mip),
        // buffer ranges and offsets. No padding or pointer to a rotating wrapper enters the key.
        static uint32_t bucket(const DescriptorKey& key)
        {
            uint64_t hash = 0;
            for (size_t i = 1; i < std::size(key.buffers); ++i)
                hash = hash * 31 + std::bit_cast<uint64_t>(key.buffers[i].buffer);
            for (const auto& image : key.images)
                hash = hash * 31 + std::bit_cast<uint64_t>(image.imageView);
            return uint32_t((hash ^ (hash >> 32)) * 0x9e3779b97f4a7c15ull >> 32);
        }

        struct Entry
        {
            DescriptorKey key;
            Samplers samplers{};
            bool valid{};
        };
        std::vector<Entry> entries;
        std::vector<VkDescriptorBufferInfo> uniforms;
        std::vector<uint8_t> pinned;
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
