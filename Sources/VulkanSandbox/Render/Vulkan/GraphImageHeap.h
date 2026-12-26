#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // One region is either a single optimal-tiled image or an existing alias pair.
    // Different regions may be used simultaneously and never overlap.
    struct GraphImageHeap
    {
        struct Region
        {
            VkMemoryRequirements requirements;
            bool display{}, dedicated{};
        };

        struct Placement
        {
            size_t region;
            VkDeviceSize offset;
        };

        VkMemoryRequirements requirements{};
        bool display{}, dedicated{};
        VkDeviceSize padding{};
        std::vector<Placement> placements;

        static Result<std::vector<GraphImageHeap>> pack(std::span<const Region> regions, bool combine)
        {
            std::vector<size_t> order;
            for (size_t i = 0; i < regions.size(); ++i)
            {
                const auto& req = regions[i].requirements;
                if (!req.size || !req.memoryTypeBits || !req.alignment || (req.alignment & (req.alignment - 1)))
                    return fail(ErrorKind::Initialization, "Invalid image region requirements");
                order.push_back(i);
            }
            // Vulkan alignments are powers of two. Place the strictest ones first.
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b)
            {
                return regions[a].requirements.alignment > regions[b].requirements.alignment;
            });

            std::vector<GraphImageHeap> heaps;
            for (auto index : order)
            {
                const auto& region = regions[index];
                const auto& req = region.requirements;
                auto it = std::ranges::find_if(heaps, [&](const GraphImageHeap& heap)
                {
                    return combine && !region.dedicated && !heap.dedicated && heap.display == region.display &&
                           (heap.requirements.memoryTypeBits & req.memoryTypeBits);
                });
                if (it == heaps.end())
                {
                    auto& heap = heaps.emplace_back();
                    heap.requirements = req;
                    heap.display = region.display;
                    heap.dedicated = region.dedicated;
                    heap.placements.push_back({index, 0});
                    continue;
                }

                auto& block = it->requirements;
                const auto pad = (req.alignment - block.size % req.alignment) % req.alignment;
                if (pad > UINT64_MAX - block.size || req.size > UINT64_MAX - block.size - pad)
                    return fail(ErrorKind::Initialization, "Image heap size overflow");
                it->padding += pad;
                it->placements.push_back({index, block.size + pad});
                block.size += pad + req.size;
                block.memoryTypeBits &= req.memoryTypeBits;
            }
            return heaps;
        }
    };
} // namespace Eugenix::Vulkan
