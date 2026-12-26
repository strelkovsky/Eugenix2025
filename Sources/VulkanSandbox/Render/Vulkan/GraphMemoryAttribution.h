#pragma once

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <map>
#include <set>
#include "GraphMemoryProfiler.h"

namespace Eugenix::Vulkan
{
    // Partition physical addresses, not resource lifetimes. Two resources can
    // use exactly the same bytes in different passes, or overlap only partly.
    struct GraphMemoryAttribution
    {
        using History = GraphMemoryProfiler;
        using Pool = History::Pool;
        using State = History::State;
        using Map = std::shared_ptr<const History::Map>;

        struct Key
        {
            Pool pool;
            State state;
            bool known;
            std::vector<std::string_view> names;
            auto operator<=>(const Key&) const = default;
        };

        struct Slice
        {
            const History::Block* block;
            size_t allocation;
            VkDeviceSize offset, bytes;
            std::vector<const History::Binding*> bindings;
        };

        struct Side
        {
            VkDeviceSize bytes{};
            std::vector<Slice> slices;
        };

        struct Row
        {
            Key key;
            Side a, b;
            int64_t delta() const { return int64_t(b.bytes) - int64_t(a.bytes); }
        };

        // Keep both immutable maps alive for all views and pass names in rows.
        Map left, right;
        bool byPass{};
        std::vector<Row> rows;

        void update(Map first, Map second, bool groupByPass = false)
        {
            if (first == left && second == right && byPass == groupByPass)
                return;
            byPass = groupByPass;
            rows.clear();
            left = std::move(first);
            right = std::move(second);
            std::map<Key, size_t> indices;
            const auto collect = [&](const Map& map, bool before)
            {
                if (!map)
                    return;
                for (const auto& block : *map)
                    partition(block, [&](Key key, Slice slice)
                    {
                        const auto [it, added] = indices.try_emplace(key, rows.size());
                        if (added)
                            rows.push_back({std::move(key)});
                        auto& row = rows[it->second];
                        auto& side = before ? row.a : row.b;
                        side.bytes += slice.bytes;
                        side.slices.push_back(std::move(slice));
                    });
            };
            collect(left, true);
            collect(right, false);
            std::stable_sort(rows.begin(), rows.end(), [](const Row& x, const Row& y)
            {
                if (std::abs(x.delta()) != std::abs(y.delta()))
                    return std::abs(x.delta()) > std::abs(y.delta());
                return x.b.bytes > y.b.bytes;
            });
        }

      private:
        void partition(const History::Block& block, auto&& emit) const
        {
            VkDeviceSize unused = block.bytes;
            if (block.owners)
            {
                std::map<size_t, std::set<VkDeviceSize>> cuts;
                for (const auto& b : *block.owners)
                {
                    auto& points = cuts[b.allocation];
                    points.insert(b.offset);
                    points.insert(b.offset + b.bytes);
                }
                for (const auto& [allocation, points] : cuts)
                    for (auto it = points.begin(); std::next(it) != points.end(); ++it)
                    {
                        Slice slice{&block, allocation, *it, *std::next(it) - *it};
                        Key key{block.pool, block.state, true};
                        for (const auto& b : *block.owners)
                            if (b.allocation == allocation && b.offset <= *it && *it < b.offset + b.bytes)
                            {
                                key.names.push_back(byPass ? b.beginPass : b.name);
                                slice.bindings.push_back(&b);
                            }
                        if (key.names.empty())
                            continue;
                        std::ranges::sort(key.names);
                        const auto duplicate = std::ranges::unique(key.names);
                        key.names.erase(duplicate.begin(), duplicate.end());
                        unused -= slice.bytes;
                        emit(std::move(key), std::move(slice));
                    }
            }
            if (unused)
                emit(Key{block.pool, block.state, bool(block.owners)}, Slice{&block, SIZE_MAX, 0, unused});
        }
    };
} // namespace Eugenix::Vulkan
