#pragma once

#include <algorithm>
#include <string_view>
#include "RenderGraph.h"

namespace Eugenix::Vulkan
{
    // Inclusive intervals in recording order. No GPU timestamps, allocations or scheduling changes.
    class ResourceLifetime
    {
        static constexpr auto none = RenderGraph::none;

      public:
        struct Span
        {
            std::string name;
            size_t first = none, last{}, slot = none;
            bool external{}, unknown{}, shared{};

            bool used() const { return first != none; }
            bool live(size_t node) const { return first <= node && node <= last; }
        };

        struct Slot
        {
            std::vector<size_t> members;
            uint64_t bytes{}, saved{};
        };

        RenderGraph graph;
        std::vector<Span> spans;
        std::vector<Slot> slots;
        std::vector<uint64_t> liveBytes;
        uint64_t catalog{}, peak{}, eligible{}, savings{};
        size_t peakNode = none, groups{}, untracked{};

        void build(const ResourceHistory::Frame& f)
        {
            graph.build(f);
            spans.clear();
            slots.clear();
            liveBytes.assign(graph.nodes.size(), 0);
            catalog = peak = eligible = savings = groups = untracked = 0;
            peakNode = none;

            std::map<std::string_view, size_t> indices;
            for (const auto& [name, item] : f.items)
            {
                indices.emplace(name, spans.size());
                spans.push_back({name});
            }
            for (size_t i = 0; i < graph.nodes.size(); ++i)
            {
                const auto& node = graph.nodes[i];
                const auto visit = [&](const RenderGraph::Names& names)
                {
                    for (const auto& name : names)
                    {
                        const auto it = indices.find(name);
                        if (it == indices.end())
                            continue; // Swapchain has no catalog allocation.
                        auto& span = spans[it->second];
                        span.first = std::min(span.first, i);
                        span.last = i;
                        span.external |= node.external.contains(name);
                        span.unknown |= node.unknown.contains(name);
                    }
                };
                visit(node.reads);
                visit(node.writes);
                visit(node.unknown);
            }

            std::ranges::sort(spans, [&](const Span& a, const Span& b)
            {
                if (a.first != b.first)
                    return a.first < b.first;
                const auto x = f.items.at(a.name).liveBytes(), y = f.items.at(b.name).liveBytes();
                return x != y ? x > y : a.name < b.name;
            });

            // Count a backing allocation once, even when several catalog names refer to it.
            struct Allocation
            {
                size_t first = none, last{}, count{};
                uint64_t bytes{};
            };
            // A packed heap contributes once to the catalog. For image liveness only
            // identical offsets represent aliases. Other regions can be live together.
            const auto region = [](const auto& item)
            {
                return std::pair{item.allocation, item.image ? item.bindingOffset : VkDeviceSize{}};
            };
            std::map<uint64_t, uint64_t> heaps;
            std::map<std::pair<uint64_t, uint64_t>, Allocation> allocations;
            for (const auto& span : spans)
            {
                const auto& item = f.items.at(span.name);
                if (!item.allocation || !item.bytes)
                    ++untracked;
                if (!item.allocation)
                    continue;
                auto& bytes = heaps[item.allocation];
                bytes = std::max(bytes, item.bytes);
                auto& a = allocations[region(item)];
                ++a.count;
                a.bytes = std::max(a.bytes, item.liveBytes());
                a.first = std::min(a.first, span.first);
                a.last = std::max(a.last, span.last);
            }
            for (const auto& [id, bytes] : heaps)
                catalog += bytes;
            std::vector<uint64_t> ending(liveBytes.size());
            for (const auto& [id, a] : allocations)
            {
                if (a.first == none)
                    continue;
                liveBytes[a.first] += a.bytes;
                ending[a.last] += a.bytes;
            }
            uint64_t live = 0;
            for (size_t i = 0; i < liveBytes.size(); ++i)
            {
                live += liveBytes[i];
                liveBytes[i] = live;
                if (live > peak)
                {
                    peak = live;
                    peakNode = i;
                }
                live -= ending[i];
            }

            for (size_t i = 0; i < spans.size(); ++i)
            {
                auto& span = spans[i];
                const auto& item = f.items.at(span.name);
                span.shared = item.allocation && allocations.at(region(item)).count > 1;
                if (f.omitted || !span.used() || span.shared || span.external || span.unknown ||
                    !item.image || !item.transientFormat || !item.allocation || !item.bytes ||
                    !graph.nodes[span.first].writes.contains(span.name))
                    continue;

                // Greedy best fit. Each slot contains an ordered, strictly disjoint chain.
                eligible += item.liveBytes();
                uint64_t best = UINT64_MAX;
                for (size_t j = 0; j < slots.size(); ++j)
                {
                    const auto& slot = slots[j];
                    const auto& other = spans[slot.members.back()];
                    const auto& prior = f.items.at(other.name);
                    if (other.last >= span.first || item.memoryType != prior.memoryType ||
                        item.transientFormat != prior.transientFormat)
                        continue;
                    const auto gap = std::max(slot.bytes, item.liveBytes()) - std::min(slot.bytes, item.liveBytes());
                    if (gap < best)
                    {
                        span.slot = j;
                        best = gap;
                    }
                }
                if (span.slot == none)
                {
                    span.slot = slots.size();
                    slots.emplace_back();
                }
                auto& slot = slots[span.slot];
                groups += slot.members.size() == 1;
                slot.members.push_back(i);
                const auto delta = std::min(slot.bytes, item.liveBytes());
                slot.saved += delta;
                savings += delta;
                slot.bytes = std::max(slot.bytes, item.liveBytes());
            }
        }

        bool candidate(const Span& span) const
        {
            return span.slot != none && slots[span.slot].members.size() > 1;
        }
    };
} // namespace Eugenix::Vulkan
