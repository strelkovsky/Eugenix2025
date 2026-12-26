#pragma once

#include <algorithm>
#include <map>
#include "GraphMemoryProfiler.h"

namespace Eugenix::Vulkan
{
    // Physical coverage of a compiled plan. Last bindings in idle allocations
    // are useful for inspection but never contribute to active waste or savings.
    struct GraphHeapAnalysis
    {
        using History = GraphMemoryProfiler;
        using State = History::State;
        using Pool = History::Pool;
        using Map = std::shared_ptr<const History::Map>;

        enum class Kind { Bound, IdleRegion, Slack, Padding, Unused, Unknown };

        struct Span
        {
            VkDeviceSize offset, bytes;
            Kind kind;
        };

        struct Row
        {
            const History::Block* block;
            size_t allocation{};
            VkDeviceSize bytes{}, covered{}, largest{}, repack{};
            size_t gaps{};
            std::vector<Span> spans;

            bool known() const { return bool(block->owners); }
            bool image() const { return block->pool == Pool::Images; }
            bool canProject() const { return known() && image() && block->layout && block->state == State::Active; }
            VkDeviceSize unused() const { return known() ? bytes - covered : 0; }
            double utilization() const { return 100.0 * double(covered) / double(bytes); }
            double fragmentation() const { return unused() ? 100.0 * (1.0 - double(largest) / double(unused())) : 0.0; }
        };

        struct Totals
        {
            VkDeviceSize active{}, cached{}, pending{}, unknown{};
            VkDeviceSize covered{}, unused{}, idleRegions{}, slack{}, padding{};
            VkDeviceSize projected{}, repack{};

            void add(const Row& row)
            {
                if (row.block->state == State::Cached)
                    cached += row.bytes;
                else if (row.block->state == State::Pending)
                    pending += row.bytes;
                else
                {
                    active += row.bytes;
                    if (!row.known())
                        unknown += row.bytes;
                    covered += row.covered;
                    unused += row.unused();
                    if (row.canProject())
                    {
                        projected += row.bytes;
                        repack += row.repack;
                    }
                    for (const auto& span : row.spans)
                    {
                        if (span.kind == Kind::IdleRegion)
                            idleRegions += span.bytes;
                        if (span.kind == Kind::Slack)
                            slack += span.bytes;
                        if (span.kind == Kind::Padding)
                            padding += span.bytes;
                    }
                }
            }
        };

        Map source;
        std::vector<Row> rows;
        Totals totals;

        void update(Map blocks)
        {
            if (source == blocks)
                return;
            rows.clear();
            totals = {};
            source = std::move(blocks);
            if (!source)
                return;
            for (const auto& block : *source)
            {
                const bool buffers = block.pool == Pool::Buffers;
                const auto count = buffers && block.layout ? block.layout->size() : 1;
                for (size_t i = 0; i < count; ++i)
                {
                    const auto size = buffers && block.layout ? (*block.layout)[i].bytes : block.bytes;
                    Row row{&block, i, size};
                    if (!row.known())
                        row.spans.push_back({0, size, Kind::Unknown});
                    else if (!buffers && block.layout)
                        images(row);
                    else
                        coverage(row);
                    measure(row);
                    totals.add(row);
                    rows.push_back(std::move(row));
                }
            }
            std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b)
            {
                if (a.block->state != b.block->state)
                    return a.block->state < b.block->state;
                return a.unused() > b.unused();
            });
        }

      private:
        static void images(Row& row)
        {
            VkDeviceSize cursor{}, packed{};
            for (const auto& region : *row.block->layout)
            {
                if (cursor < region.offset)
                    row.spans.push_back({cursor, region.offset - cursor, Kind::Padding});
                VkDeviceSize used{};
                for (const auto& view : *row.block->owners)
                    if (view.offset == region.offset)
                        used = std::max(used, view.bytes);

                if (used)
                {
                    row.spans.push_back({region.offset, used, Kind::Bound});
                    // Keep the original grouping, order, alignment and memory type.
                    // Each new aligned offset is <= its original offset.
                    packed += (region.alignment - packed % region.alignment) % region.alignment;
                    packed += used;
                }
                if (used < region.bytes)
                    row.spans.push_back({region.offset + used, region.bytes - used, used ? Kind::Slack : Kind::IdleRegion});
                cursor = region.offset + region.bytes;
            }
            if (cursor < row.bytes)
                row.spans.push_back({cursor, row.bytes - cursor, Kind::Padding});
            if (row.canProject())
                row.repack = row.bytes - packed;
        }

        // Buffer segments can overlap partially. Version 2 has binding offsets
        // but no capacities for individual dedicated allocations.
        static void coverage(Row& row)
        {
            using Interval = std::pair<VkDeviceSize, VkDeviceSize>;
            std::map<size_t, std::vector<Interval>> ranges;
            const bool aggregate = !row.image() && !row.block->layout && row.block->count > 1;
            for (const auto& b : *row.block->owners)
                if (aggregate || b.allocation == row.allocation)
                    ranges[b.allocation].emplace_back(b.offset, b.offset + b.bytes);

            VkDeviceSize covered{};
            for (auto& [index, intervals] : ranges)
            {
                std::ranges::sort(intervals);
                VkDeviceSize cursor{};
                for (const auto& [start, end] : intervals)
                {
                    if (end <= cursor)
                        continue;
                    if (!aggregate && start > cursor)
                        row.spans.push_back({cursor, start - cursor, Kind::Unused});
                    const auto begin = std::max(cursor, start);
                    covered += end - begin;
                    if (!aggregate)
                        row.spans.push_back({begin, end - begin, Kind::Bound});
                    cursor = end;
                }
                if (!aggregate && cursor < row.bytes)
                    row.spans.push_back({cursor, row.bytes - cursor, Kind::Unused});
            }
            if (aggregate)
                row.covered = covered;
            else if (ranges.empty())
                row.spans.push_back({0, row.bytes, Kind::Unused});
        }

        static void measure(Row& row)
        {
            VkDeviceSize gap{};
            for (const auto& span : row.spans)
            {
                if (span.kind == Kind::Bound)
                {
                    gap = 0;
                    row.covered += span.bytes;
                }
                else if (span.kind != Kind::Unknown)
                {
                    if (!gap)
                        ++row.gaps;
                    gap += span.bytes;
                    row.largest = std::max(row.largest, gap);
                }
            }
        }
    };
} // namespace Eugenix::Vulkan
