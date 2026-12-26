#pragma once

#include "GraphImageOptimizer.h"

namespace Eugenix::Vulkan
{
    // Match whole lifetime-tested groups to existing regions. Never combine two
    // groups here: they may overlap, even when individual views look compatible.
    struct GraphImageCache
    {
        struct Shape
        {
            VkExtent2D extent;
            VkFormat format;
        };

        struct Region
        {
            VkDeviceSize bytes, offset;
            uint32_t type;
            bool display, extend;
            std::vector<Shape> views;
            size_t heap{};
            VkDeviceSize heapBytes{};

            bool accepts(const GraphImageHeap::Region& alias) const
            {
                const auto& req = alias.requirements;
                return extend && !alias.dedicated && req.size && req.size <= bytes &&
                       req.alignment && offset % req.alignment == 0 &&
                       type < 32 && (req.memoryTypeBits & (1u << type));
            }
        };

        struct Match
        {
            size_t region = SIZE_MAX;
            size_t missing{};
            std::vector<size_t> views;
        };

        static std::vector<Match> assign(const GraphImageOptimizer::Blocks& blocks,
                                         std::span<const GraphImageOptimizer::Requirements> sizes,
                                         std::span<const Region> cache, VkDeviceSize limit = UINT64_MAX)
        {
            if (cache.empty())
                return std::vector<Match>(blocks.size());

            std::vector<std::vector<Match>> choices(blocks.size());
            std::vector<VkDeviceSize> cost(blocks.size());
            for (size_t i = 0; i < blocks.size(); ++i)
            {
                const auto& group = blocks[i].images;
                for (const auto& image : group)
                {
                    const auto& size = sizes[image.slot];
                    const auto& req = group.size() > 1 ? size.alias : size.single;
                    cost[i] = std::max(cost[i], req.requirements.size);
                }

                for (size_t j = 0; j < cache.size(); ++j)
                {
                    const auto& slot = cache[j];
                    if (slot.views.empty() || group.empty() || group.front().display != slot.display ||
                        group.front().format != slot.views.front().format)
                        continue;

                    Match match{j};
                    for (const auto& image : group)
                    {
                        size_t view = SIZE_MAX;
                        for (size_t n = 0; n < slot.views.size(); ++n)
                        {
                            const auto& shape = slot.views[n];
                            if (shape.extent.width == image.extent.width && shape.extent.height == image.extent.height &&
                                shape.format == image.format && std::ranges::find(match.views, n) == match.views.end())
                            {
                                view = n;
                                break;
                            }
                        }
                        if (view == SIZE_MAX)
                        {
                            if (!slot.accepts(sizes[image.slot].alias))
                                break;
                            ++match.missing;
                        }
                        match.views.push_back(view);
                    }
                    if (match.views.size() == group.size())
                        choices[i].push_back(std::move(match));
                }

                // Prefer existing handles, then the tightest compatible region.
                std::stable_sort(choices[i].begin(), choices[i].end(), [&](const Match& a, const Match& b)
                {
                    if (a.missing != b.missing)
                        return a.missing < b.missing;
                    return cache[a.region].bytes < cache[b.region].bytes;
                });
            }

            // Weighted bipartite matching. Reserve expensive groups first and
            // reroute a previous assignment only if it can still be satisfied.
            auto order = GraphImageOptimizer::bindingOrder(blocks);
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return cost[a] > cost[b]; });
            std::vector<bool> allowed(cache.size(), true);
            auto result = match(choices, order, allowed);
            if (limit == UINT64_MAX)
                return result;

            // Prefer a complete assignment on fewer heaps under pressure. Removing
            // an entire heap is useful only when no new allocation is required.
            std::vector<size_t> active;
            VkDeviceSize bytes = 0;
            for (const auto& item : result)
            {
                if (item.region == SIZE_MAX)
                    return result;
                const auto& region = cache[item.region];
                if (std::ranges::none_of(active, [&](size_t i) { return cache[i].heap == region.heap; }))
                {
                    active.push_back(item.region);
                    bytes += region.heapBytes;
                }
            }
            if (bytes <= limit)
                return result;

            std::stable_sort(active.begin(), active.end(), [&](size_t a, size_t b)
            {
                return cache[a].heapBytes > cache[b].heapBytes;
            });
            for (size_t i = 0; i < cache.size(); ++i)
                allowed[i] = std::ranges::any_of(active, [&](size_t j) { return cache[i].heap == cache[j].heap; });
            for (size_t index : active)
            {
                const auto allowHeap = [&](bool enabled)
                {
                    for (size_t i = 0; i < cache.size(); ++i)
                        if (cache[i].heap == cache[index].heap)
                            allowed[i] = enabled;
                };
                allowHeap(false);
                auto compact = match(choices, order, allowed);
                if (std::ranges::any_of(compact, [](const Match& item) { return item.region == SIZE_MAX; }))
                {
                    allowHeap(true);
                    continue;
                }
                result = std::move(compact);
                bytes -= cache[index].heapBytes;
                if (bytes <= limit)
                    break;
            }
            return result;
        }

      private:
        static std::vector<Match> match(const std::vector<std::vector<Match>>& choices,
                                        std::span<const size_t> order, const std::vector<bool>& allowed)
        {
            std::vector<Match> result(choices.size());
            std::vector<size_t> owner(allowed.size(), SIZE_MAX);
            std::vector<bool> seen(allowed.size());
            for (auto index : order)
            {
                const auto place = [&](auto&& self, size_t i, bool extend) -> bool
                {
                    for (const auto& option : choices[i])
                    {
                        const auto j = option.region;
                        if (!allowed[j] || seen[j] || (!extend && option.missing))
                            continue;
                        seen[j] = true;
                        if (owner[j] != SIZE_MAX && !self(self, owner[j], extend))
                            continue;
                        owner[j] = i;
                        result[i] = option;
                        return true;
                    }
                    return false;
                };
                // First look for a path made entirely of existing views. A local
                // exact match must not force another group to create a new alias.
                std::fill(seen.begin(), seen.end(), false);
                if (!place(place, index, false))
                {
                    std::fill(seen.begin(), seen.end(), false);
                    place(place, index, true);
                }
            }
            return result;
        }
    };
} // namespace Eugenix::Vulkan
