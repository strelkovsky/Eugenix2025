#pragma once

#include "GraphImageHeap.h"
#include "GraphImageLayouts.h"

namespace Eugenix::Vulkan
{
    // Search only when the compiled scratch plan changes. The first-fit plan wins ties.
    struct GraphImageOptimizer
    {
        using Layouts = GraphImageLayouts;
        using Blocks = std::vector<Layouts::Allocation>;
        using Region = GraphImageHeap::Region;

        struct Requirements
        {
            Region single{}, alias{};
        };

        struct Stats
        {
            VkDeviceSize first{}, selected{};
            size_t visited{};
            bool limited{};
            const char* strategy = "first";
        };

        // Keep the packing order identical to the cache's longest-prefix reservation order.
        static std::vector<size_t> bindingOrder(const Blocks& blocks)
        {
            std::vector<size_t> order;
            for (size_t i = 0; i < blocks.size(); ++i)
                order.push_back(i);
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b)
            {
                return blocks[a].images.size() > blocks[b].images.size();
            });
            return order;
        }

        // Input is the validated, live first-fit plan from GraphImageLayouts::allocate.
        static Result<Stats> optimize(const Layouts::Plan& plan, Blocks& blocks,
                                      std::span<const Requirements> sizes, bool fixedResolution,
                                      size_t budget = 4096)
        {
            Stats stats;
            std::vector<Layouts::Request> live;
            for (const auto& block : blocks)
            {
                if (block.images.empty())
                    return fail(ErrorKind::InvalidState, "Empty image optimization group");
                for (auto image : block.images)
                {
                    if (image.slot >= sizes.size() || image.slot >= plan.lifetimes.size())
                        return fail(ErrorKind::InvalidState, "Missing image requirements");
                    // During DRS, groups in the display domain must survive scale changes.
                    if (fixedResolution)
                        image.display = false;
                    live.push_back(image);
                }
            }

            const auto region = [&](const Layouts::Allocation& block)
            {
                const auto& owner = block.images.front();
                Region result = sizes[owner.slot].single;
                result.display = owner.display;
                if (block.images.size() == 1)
                    return result;

                auto& req = result.requirements;
                req = {0, 0, UINT32_MAX};
                for (const auto& member : block.images)
                {
                    const auto& alias = sizes[member.slot].alias;
                    const auto& next = alias.requirements;
                    if (alias.dedicated || !next.size || !next.alignment)
                    {
                        req.memoryTypeBits = 0;
                        break;
                    }
                    req.memoryTypeBits &= next.memoryTypeBits;
                    req.size = std::max(req.size, next.size);
                    req.alignment = std::max(req.alignment, next.alignment);
                }
                result.dedicated = false;
                return result;
            };

            // Evaluate cold heaps, including padding. Cached views are never rebound.
            const auto cost = [&](const Blocks& candidate) -> Result<VkDeviceSize>
            {
                std::vector<Region> regions;
                for (auto i : bindingOrder(candidate))
                    regions.push_back(region(candidate[i]));
                auto heaps = GraphImageHeap::pack(regions, true);
                if (!heaps)
                    return std::unexpected(heaps.error());
                VkDeviceSize total = 0;
                for (const auto& heap : *heaps)
                {
                    if (heap.requirements.size > UINT64_MAX - total)
                        return fail(ErrorKind::Initialization, "Image plan size overflow");
                    total += heap.requirements.size;
                }
                return total;
            };

            // If the original groups need driver-specific splitting, let bindScratch
            // perform its normal fallback instead of reporting a fictitious baseline.
            for (const auto& block : blocks)
                if (!region(block).requirements.memoryTypeBits)
                    return stats;

            EX_ASSIGN(stats.first, cost(blocks));
            stats.selected = stats.first;
            std::stable_sort(live.begin(), live.end(), [&](const auto& a, const auto& b)
            {
                return sizes[a.slot].single.requirements.size > sizes[b.slot].single.requirements.size;
            });

            const auto minimum = [&](const Layouts::Request& image)
            {
                const auto& size = sizes[image.slot];
                const auto bytes = size.single.requirements.size;
                if (image.pinned || size.alias.dedicated || !size.alias.requirements.memoryTypeBits)
                    return bytes;
                return std::min(bytes, size.alias.requirements.size);
            };

            // If a pass needs k simultaneous images of at least X bytes, every
            // placement needs k regions that large, even when other passes differ.
            std::vector<VkDeviceSize> floor, simultaneous;
            for (size_t pass = 0; pass < plan.steps.size(); ++pass)
            {
                simultaneous.clear();
                for (const auto& image : live)
                {
                    const auto& ranges = plan.lifetimes[image.slot].ranges;
                    if (image.pinned || std::ranges::any_of(ranges, [&](Layouts::Range range)
                        { return range.first <= pass && pass <= range.last; }))
                        simultaneous.push_back(minimum(image));
                }
                std::ranges::sort(simultaneous, std::ranges::greater{});
                if (floor.size() < simultaneous.size())
                    floor.resize(simultaneous.size());
                for (size_t i = 0; i < simultaneous.size(); ++i)
                    floor[i] = std::max(floor[i], simultaneous[i]);
            }

            // Enumerate each partition once. The first leaf is weighted first-fit.
            // A singleton may become smaller with ALIAS_BIT, so use the smaller
            // requirement until a second member fixes the region's creation flags.
            Blocks candidate;
            const auto search = [&](auto&& self, size_t index) -> Result<>
            {
                if (stats.visited >= budget)
                {
                    stats.limited = true;
                    return {};
                }
                ++stats.visited;
                // Each partial group survives in every descendant. Combine its
                // minimum cost with the per-rank floor, without double counting.
                simultaneous.clear();
                for (const auto& block : candidate)
                    simultaneous.push_back(block.images.size() == 1 ? minimum(block.images.front())
                                                                    : region(block).requirements.size);
                std::ranges::sort(simultaneous, std::ranges::greater{});
                VkDeviceSize bound = 0;
                for (size_t i = 0; i < std::max(simultaneous.size(), floor.size()); ++i)
                {
                    const auto bytes = std::max(i < simultaneous.size() ? simultaneous[i] : 0,
                                                i < floor.size() ? floor[i] : 0);
                    if (bytes >= stats.selected - bound)
                        return {};
                    bound += bytes;
                }

                if (index == live.size())
                {
                    VkDeviceSize bytes{};
                    EX_ASSIGN(bytes, cost(candidate));
                    if (bytes < stats.selected)
                    {
                        stats.selected = bytes;
                        stats.strategy = stats.visited == live.size() + 1 ? "weighted" : "search";
                        blocks = candidate;
                    }
                    return {};
                }

                const auto& image = live[index];
                for (size_t i = 0; i < candidate.size(); ++i)
                {
                    if (!Layouts::fits(plan, candidate[i], image))
                        continue;
                    candidate[i].images.push_back(image);
                    if (region(candidate[i]).requirements.memoryTypeBits)
                        EX_TRY(self(self, index + 1));
                    candidate[i].images.pop_back();
                    if (stats.limited)
                        return {};
                }
                candidate.push_back({{image}});
                EX_TRY(self(self, index + 1));
                candidate.pop_back();
                return {};
            };
            EX_TRY(search(search, 0));
            return stats;
        }
    };
} // namespace Eugenix::Vulkan
