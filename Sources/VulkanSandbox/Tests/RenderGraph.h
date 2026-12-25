#pragma once

#include <set>
#include "ResourceHistory.h"

namespace Eugenix::Vulkan
{
    // A view of observed producer -> consumer relationships in one frame, never a submission plan.
    class RenderGraph
    {
        using History = ResourceHistory;
        using Access = History::Access;
        using Op = History::Op;

      public:
        enum class Kind { Graphics, Compute, Transfer, Screen };
        enum class View { Neighbors, All, Upstream, Downstream };
        static constexpr size_t none = SIZE_MAX;
        static constexpr const char* swapchain = "Swapchain";
        using Names = std::set<std::string>;

        struct Node
        {
            size_t pass{}; // 1-based. Transfer groups are identified by their position between passes.
            Kind kind{};
            std::string name;
            std::vector<size_t> commands;
            Names reads, writes, external, unknown;
            std::vector<size_t> incoming, outgoing;
        };

        struct Edge
        {
            size_t from{}, to{};
            Names resources;
        };

        std::vector<Node> nodes;
        std::vector<Edge> edges;

        void build(const History::Frame& frame)
        {
            nodes.clear();
            edges.clear();
            _pairs.clear();
            const auto& calls = frame.calls;
            // Keep transfer operations between passes, including those after a clear-only pass.
            std::vector<size_t> slots(2 * calls.passes.size() + 1, none);
            for (const auto& event : frame.events)
                if (!event.pass && event.op != Op::Global && event.op != Op::Barrier && event.afterPass <= calls.passes.size())
                    slots[2 * event.afterPass] = 0;

            size_t screen = none;
            for (size_t i = 0; i < slots.size(); ++i)
            {
                if (i % 2 == 0 && slots[i] == none)
                    continue;
                slots[i] = nodes.size();
                auto& node = nodes.emplace_back();
                if (i % 2 == 0)
                {
                    node.kind = Kind::Transfer;
                    node.name = i ? "Transfers after #" + std::to_string(i / 2) : "Uploads / transfers";
                    continue;
                }
                const auto& pass = calls.passes[i / 2];
                node.pass = i / 2 + 1;
                node.name = (pass.name.empty() ? "Attachments" : pass.name) + pass.suffix;
                if (pass.screen)
                {
                    node.kind = Kind::Screen;
                    if (pass.screenLoad)
                        read(screen, slots[i], swapchain);
                    node.writes.insert(swapchain);
                    screen = slots[i];
                }
            }
            for (size_t i = 0; i < calls.rows.size(); ++i)
            {
                const auto& row = calls.rows[i];
                auto& node = nodes[slots[2 * row.pass + 1]];
                node.commands.push_back(i);
                if (row.command.kind == DrawTrace::Kind::Dispatch)
                    node.kind = Kind::Compute;
            }

            for (const auto& [name, item] : frame.items)
            {
                if (item.links.empty())
                    continue;
                Versions versions;
                for (const auto& link : item.links)
                {
                    const auto* r = link.binding;
                    const auto* e = r ? nullptr : &frame.events[link.index];
                    const bool discard = e && e->op == Op::Barrier && e->from == VK_IMAGE_LAYOUT_UNDEFINED;
                    if (!discard && (link.access == Access::Barrier || link.access == Access::Global))
                        continue;
                    const size_t slot = link.pass ? 2 * link.pass - 1 : 2 * e->afterPass;
                    if (!discard && (slot >= slots.size() || slots[slot] == none))
                        continue;
                    const size_t id = discard ? none : slots[slot];
                    const bool reading = link.access == Access::Read || link.access == Access::ReadWrite;
                    const bool writing = link.access == Access::Write || link.access == Access::ReadWrite;
                    if (id != none)
                    {
                        if (reading)
                            nodes[id].reads.insert(name);
                        if (writing)
                            nodes[id].writes.insert(name);
                        if (link.access == Access::Storage)
                            nodes[id].unknown.insert(name);
                    }
                    const auto range = [&](uint64_t first, uint64_t end)
                    {
                        if (first >= end)
                            return;
                        if (reading)
                            versions.sources(first, end, [&](size_t src) { read(src, id, name); });
                        // An unspecified storage access breaks provenance instead of inventing a producer.
                        if (writing || discard || link.access == Access::Storage)
                            versions.assign(first, end, writing ? id : none);
                    };
                    if (item.image)
                    {
                        const auto mip = r ? r->mip : e->mip;
                        const auto levels = r ? r->levels : e->levels;
                        const auto layer = r ? r->layer : e->layer;
                        const auto layers = r ? r->layers : e->layers;
                        for (unsigned j = 0; j < levels; ++j)
                        {
                            const uint64_t first = (uint64_t(mip + j) << 32) + layer;
                            range(first, first + layers);
                        }
                    }
                    else
                    {
                        const auto offset = r ? r->offset : e->offset;
                        const auto bytes = e ? e->bytes : 0;
                        // A descriptor or vertex stream has a known base but not a measured shader footprint.
                        range(offset, bytes && bytes < UINT64_MAX - offset ? offset + bytes : UINT64_MAX);
                    }
                }
            }
        }

        // Slots are in command recording order, so a single forward/backward scan finds a transitive cone.
        std::vector<bool> visible(size_t selected, View view) const
        {
            std::vector<bool> result(nodes.size(), view == View::All);
            if (selected >= nodes.size() || view == View::All)
                return result;
            result[selected] = true;
            if (view == View::Neighbors)
            {
                for (auto e : nodes[selected].incoming)
                    result[edges[e].from] = true;
                for (auto e : nodes[selected].outgoing)
                    result[edges[e].to] = true;
            }
            else if (view == View::Upstream)
            {
                for (size_t i = selected + 1; i-- > 0;)
                    if (result[i])
                        for (auto e : nodes[i].incoming)
                            result[edges[e].from] = true;
            }
            else
                for (size_t i = selected; i < nodes.size(); ++i)
                    if (result[i])
                        for (auto e : nodes[i].outgoing)
                            result[edges[e].to] = true;
            return result;
        }

      private:
        // Half-open intervals. A partial overwrite keeps both surviving ranges of the original version.
        struct Versions
        {
            std::map<uint64_t, size_t> values{{0, none}};

            void sources(uint64_t first, uint64_t end, auto visit) const
            {
                for (auto it = std::prev(values.upper_bound(first)); it != values.end() && it->first < end; ++it)
                    visit(it->second);
            }

            void assign(uint64_t first, uint64_t end, size_t writer)
            {
                const auto tail = std::prev(values.upper_bound(end))->second;
                values.erase(values.lower_bound(first), values.lower_bound(end));
                values[first] = writer;
                values[end] = tail;
            }
        };

        std::map<std::pair<size_t, size_t>, size_t> _pairs;

        void read(size_t from, size_t to, const std::string& name)
        {
            nodes[to].reads.insert(name);
            if (from == none)
                nodes[to].external.insert(name);
            else if (from < to)
            {
                auto [it, fresh] = _pairs.try_emplace(std::pair{from, to}, edges.size());
                if (fresh)
                {
                    nodes[from].outgoing.push_back(edges.size());
                    nodes[to].incoming.push_back(edges.size());
                    edges.push_back({from, to});
                }
                edges[it->second].resources.insert(name);
            }
        }
    };
} // namespace Eugenix::Vulkan
