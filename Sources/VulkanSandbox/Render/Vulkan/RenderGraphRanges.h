#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <set>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // One aspect per image slot. Unspecified ranges span the declared view.
    struct GraphImageRange
    {
        uint32_t mip{}, levels = VK_REMAINING_MIP_LEVELS;
        uint32_t layer{}, layers = VK_REMAINING_ARRAY_LAYERS;
        auto operator<=>(const GraphImageRange&) const = default;
    };

    struct GraphImageSlice
    {
        size_t image{};
        uint32_t mip{}, layer{};
        auto operator<=>(const GraphImageSlice&) const = default;
    };

    struct GraphImageShape
    {
        uint32_t levels = 1, layers = 1;

        bool visit(size_t image, GraphImageRange range, auto emit) const
        {
            if (range.mip >= levels || range.layer >= layers)
                return false;
            if (range.levels == VK_REMAINING_MIP_LEVELS)
                range.levels = levels - range.mip;
            if (range.layers == VK_REMAINING_ARRAY_LAYERS)
                range.layers = layers - range.layer;
            if (!range.levels || !range.layers || range.levels > levels - range.mip || range.layers > layers - range.layer)
                return false;

            for (uint32_t m = 0; m < range.levels; ++m)
                for (uint32_t l = 0; l < range.layers; ++l)
                    emit(GraphImageSlice{image, range.mip + m, range.layer + l});
            return true;
        }
    };

    struct GraphBufferRange
    {
        VkDeviceSize offset{}, bytes = VK_WHOLE_SIZE;
        auto operator<=>(const GraphBufferRange&) const = default;

        bool fits(VkDeviceSize size) const
        {
            return bytes && offset < size && (bytes == VK_WHOLE_SIZE || bytes <= size - offset);
        }

        VkDeviceSize end(VkDeviceSize size) const
        {
            return bytes == VK_WHOLE_SIZE ? size : offset + bytes;
        }
    };

    // Cut at all declared boundaries before resolving producers. A read may span
    // multiple writers, and an overwrite only waits for readers of its own bytes.
    class GraphBufferPartition
    {
      public:
        explicit GraphBufferPartition(VkDeviceSize size) : _size(size) {}

        bool add(GraphBufferRange range)
        {
            if (!range.fits(_size))
                return false;
            _cuts.insert(range.offset);
            _cuts.insert(range.end(_size));
            return true;
        }

        void visit(GraphBufferRange range, auto emit) const
        {
            const auto end = range.end(_size);
            auto it = _cuts.find(range.offset);
            while (*it < end)
            {
                const auto start = *it++;
                emit(GraphBufferRange{start, *it == VK_WHOLE_SIZE ? VK_WHOLE_SIZE : *it - start});
            }
        }

      private:
        VkDeviceSize _size;
        std::set<VkDeviceSize> _cuts;
    };
} // namespace Eugenix::Vulkan
