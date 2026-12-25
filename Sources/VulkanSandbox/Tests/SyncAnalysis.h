#pragma once

#include "ResourceHistory.h"

namespace Eugenix::Vulkan
{
    // Diagnostic direct-scope matching, not an implementation of Vulkan synchronization validation.
    // The analysis owns indices and names only. A capture can be evicted without retaining GPU objects.
    class SyncAnalysis
    {
        using History = ResourceHistory;
        using Frame = History::Frame;
        using Item = History::Item;
        using Link = History::Link;
        using Event = History::Event;
        using Access = History::Access;
        using Op = History::Op;
        using Stage = VkPipelineStageFlags2;
        using Mask = VkAccessFlags2;

      public:
        enum class Hazard { RAW, WAR, WAW };
        enum class Verdict { Direct, Gap, Scope, Chain, Linked };
        static constexpr size_t none = SIZE_MAX;
        static constexpr size_t limit = 32768;

        struct Barrier
        {
            std::string name;
            size_t event{}, order{}, matches{};
            bool broad{}, generic{}, repeated{};
        };

        struct Scope
        {
            Stage stages{};
            Mask reads{}, writes{};
        };

        struct Dependency
        {
            std::string name;
            size_t producer{}, consumer{}; // Indices into this resource's links.
            uint64_t first{}, end{};
            Hazard hazard{};
            Verdict result = Verdict::Gap;
            size_t barrier = none, candidates{}, order{}, uses{1}, firstBarrier = none;
            uint32_t levels{1};
        };

        std::vector<Barrier> barriers;
        std::vector<Dependency> dependencies;
        size_t images{}, buffers{}, globals{}, broad{}, generic{}, repeated{}, review{}, linked{}, unknown{};
        bool limited{};

        void build(const Frame& f)
        {
            barriers.clear();
            dependencies.clear();
            images = buffers = globals = broad = generic = repeated = review = linked = unknown = 0;
            limited = false;
            _work = 0;
            _byEvent.assign(f.events.size(), none);

            for (const auto& link : f.global)
                append("Global", link);
            for (const auto& link : f.swapchain)
                append("Swapchain", link);
            for (const auto& [name, item] : f.items)
                for (const auto& link : item.links)
                    if (link.access == Access::Barrier)
                        append(name, link);

            std::ranges::sort(barriers, {}, &Barrier::order);
            for (size_t i = 0; i < barriers.size(); ++i)
            {
                auto& b = barriers[i];
                const auto& e = f.events[b.event];
                _byEvent[b.event] = i;
                globals += e.op == Op::Global;
                images += e.op == Op::Barrier;
                buffers += e.op == Op::BufferBarrier;
                b.broad = ((e.srcStage | e.dstStage) & (VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT |
                                                        VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT)) != 0;
                b.generic = ((e.srcAccess | e.dstAccess) & (VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT)) != 0;
                broad += b.broad;
                generic += b.generic;
                if (i && !f.omitted && b.order == barriers[i - 1].order + 1 && b.name == barriers[i - 1].name)
                {
                    const auto& p = f.events[barriers[i - 1].event];
                    // Equal layouts alone say nothing about whether a dependency is necessary.
                    b.repeated = p.before == e.before && p.pass == e.pass && p.afterPass == e.afterPass &&
                                 p.op == e.op && p.from == e.from && p.to == e.to && e.from == e.to &&
                                 p.srcStage == e.srcStage && p.dstStage == e.dstStage &&
                                 p.srcAccess == e.srcAccess && p.dstAccess == e.dstAccess &&
                                 p.offset == e.offset && p.bytes == e.bytes &&
                                 p.mip == e.mip && p.layer == e.layer && p.layers == e.layers && p.levels == e.levels;
                    repeated += b.repeated;
                }
            }

            // Missing events could include the very barrier being sought.
            if (f.omitted)
                return;
            for (const auto& [name, item] : f.items)
            {
                unknown += item.storage;
                if (!item.writes || item.links.size() < 2)
                    continue;
                scan(f, name, item);
                if (limited)
                    break;
            }
            std::ranges::stable_sort(dependencies, {}, &Dependency::order);
        }

        static Scope scope(const Frame& f, const Item& item, const Link& link)
        {
            using Role = DrawTrace::Role;
            constexpr Scope color{VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                  VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
            constexpr Scope depth{VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                  VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
            if (const auto* r = link.binding)
            {
                switch (r->role)
                {
                    case Role::Attachment: return r->slot == 4 ? depth : color;
                    case Role::Vertex: return {VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT};
                    case Role::Index: return {VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT};
                    case Role::Arguments:
                    case Role::Counter: return {VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT};
                    case Role::Descriptor: break;
                }
                // Graphics descriptor visibility is not reflected per use. Accept any graphics shader.
                const Stage stages = f.calls.rows[link.index].command.kind == DrawTrace::Kind::Dispatch ?
                                     VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT : graphicsShaders;
                if (!item.image && (r->slot == 0 || r->slot == 14))
                    return {stages, VK_ACCESS_2_UNIFORM_READ_BIT};
                const bool sampled = item.image && r->slot != 12;
                return {stages, VK_ACCESS_2_SHADER_READ_BIT | (sampled ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT :
                                                                       VK_ACCESS_2_SHADER_STORAGE_READ_BIT),
                        VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
            }
            const auto& e = f.events[link.index];
            if (e.op == Op::Load || e.op == Op::Clear || e.op == Op::Resolve)
                return e.depth ? depth : color;
            const auto stage = e.op == Op::BlitRead || e.op == Op::BlitWrite ? VK_PIPELINE_STAGE_2_BLIT_BIT :
                               (e.op == Op::Fill || e.op == Op::Update) ? VK_PIPELINE_STAGE_2_CLEAR_BIT : VK_PIPELINE_STAGE_2_COPY_BIT;
            return {stage, VK_ACCESS_2_TRANSFER_READ_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
        }

        static constexpr Stage graphicsShaders =
            VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT |
            VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT | VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT |
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT |
            VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT;
      private:
        static constexpr Stage inputs = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT;
        static constexpr Stage transfers = VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT |
                                           VK_PIPELINE_STAGE_2_CLEAR_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT;
        std::vector<size_t> _byEvent;
        size_t _work{};

        void append(const std::string& name, const Link& link)
        {
            barriers.push_back({name, link.index, link.order});
        }

        static bool stagesMatch(Stage mask, Stage stages)
        {
            if (mask & VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT)
                return true;
            if (mask & VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT)
                mask |= graphicsShaders | inputs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT |
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
            if (mask & VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT)
                mask |= inputs;
            if (mask & VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT)
                mask |= transfers;
            if (mask & VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT)
                mask |= graphicsShaders & ~VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            return (mask & stages) != 0;
        }

        static bool matches(const Event& e, Hazard hazard, Scope src, Scope dst)
        {
            if (!stagesMatch(e.srcStage, src.stages) || !stagesMatch(e.dstStage, dst.stages))
                return false;
            if (hazard == Hazard::WAR)
                return true; // An execution dependency can order a read before a write.
            const Mask needed = hazard == Hazard::RAW ? dst.reads | VK_ACCESS_2_MEMORY_READ_BIT :
                                                       dst.writes | VK_ACCESS_2_MEMORY_WRITE_BIT;
            return (e.srcAccess & (src.writes | VK_ACCESS_2_MEMORY_WRITE_BIT)) && (e.dstAccess & needed);
        }

        struct State
        {
            size_t writer = none, reader = none, lastRaw = none;
        };

        void scan(const Frame& f, const std::string& name, const Item& item)
        {
            // Split on both accesses and barriers: a barrier on mip 0 cannot protect a read of mip 1.
            std::map<uint64_t, State> ranges{{0, {}}};
            const auto split = [&](uint64_t at)
            {
                const auto it = std::prev(ranges.upper_bound(at));
                return ranges.try_emplace(at, it->second).first;
            };
            std::vector<Link> local;
            for (size_t i = 0; i < item.links.size() && !limited; ++i)
            {
                const auto& link = item.links[i];
                if (link.access == Access::Barrier)
                    local.push_back(link);
                f.ranges(item, link, [&](uint64_t first, uint64_t end)
                {
                    if (first >= end || limited)
                        return;
                    const auto stop = split(end);
                    for (auto it = split(first); it != stop && !limited; ++it)
                    {
                        if (++_work > limit * 32)
                        {
                            limited = true;
                            break;
                        }
                        auto& state = it->second;
                        const auto pair = [&](size_t prior, Hazard hazard)
                        {
                            if (prior == none || limited)
                                return;
                            const auto& before = item.links[prior];
                            if (link.pass && link.pass == before.pass)
                                return;
                            const auto last = std::next(it)->first;
                            if (hazard == Hazard::RAW && link.pass && link.binding)
                            {
                                // Keep one representative for repeated equivalent reads in a pass. Do not
                                // merge across a barrier, a changed range or a change of binding role.
                                if (state.lastRaw != none)
                                {
                                    auto& previous = dependencies[state.lastRaw];
                                    const auto& use = item.links[previous.consumer];
                                    const auto mip = item.image ? (it->first >> 32) - (previous.first >> 32) : 0;
                                    if (use.pass == link.pass && use.binding && mip < previous.levels &&
                                        previous.first + (mip << 32) == it->first && previous.end + (mip << 32) == last &&
                                        use.binding->mip == link.binding->mip && use.binding->levels == link.binding->levels &&
                                        use.binding->layer == link.binding->layer && use.binding->layers == link.binding->layers &&
                                        use.binding->offset == link.binding->offset && use.binding->role == link.binding->role &&
                                        use.binding->slot == link.binding->slot &&
                                        (local.empty() || local.back().order < use.order) &&
                                        (f.global.empty() || std::ranges::lower_bound(f.global, link.order, {}, &Link::order) ==
                                                             std::ranges::lower_bound(f.global, use.order, {}, &Link::order)))
                                    {
                                        if (!mip)
                                            ++previous.uses;
                                        return;
                                    }
                                }
                            }
                            compare(f, item, local, {name, prior, i, it->first, last, hazard});
                            if (!limited && hazard == Hazard::RAW && link.pass && link.binding)
                                state.lastRaw = dependencies.size() - 1;
                        };
                        if (link.access == Access::Storage)
                            state = {};
                        if (link.access == Access::Read || link.access == Access::ReadWrite)
                            pair(state.writer, Hazard::RAW);
                        if (link.access == Access::Write || link.access == Access::ReadWrite)
                        {
                            pair(state.writer, Hazard::WAW);
                            pair(state.reader, Hazard::WAR);
                            state = {i, none};
                        }
                        else if (link.access == Access::Read)
                            state.reader = i;
                    }
                });
            }
        }

        void compare(const Frame& f, const Item& item, const std::vector<Link>& local, Dependency d)
        {
            const auto& a = item.links[d.producer];
            const auto& b = item.links[d.consumer];
            d.order = b.order;
            const auto src = scope(f, item, a), dst = scope(f, item, b);
            size_t firstImage = none;
            const Event* previous = nullptr;
            bool connected = true;
            const auto consider = [&](const std::vector<Link>& links)
            {
                auto it = std::ranges::upper_bound(links, a.order, {}, &Link::order);
                for (; it != links.end() && it->order < b.order; ++it)
                {
                    if (++_work > limit * 32)
                    {
                        limited = true;
                        return;
                    }
                    const auto& e = f.events[it->index];
                    if (e.op == Op::BufferBarrier &&
                        (d.first < e.offset || (e.bytes != VK_WHOLE_SIZE && d.end - e.offset > e.bytes)))
                        continue;
                    if (e.op == Op::Barrier)
                    {
                        const auto mip = d.first >> 32;
                        const auto layer = uint32_t(d.first);
                        if (mip < e.mip || mip - e.mip >= e.levels || layer < e.layer || layer - e.layer >= e.layers)
                            continue;
                        // A whole-image transition may cover a narrower mip dependency.
                        // Require full coverage of its destination, not just an intersection.
                        if (!previous)
                            firstImage = _byEvent[it->index];
                        else
                            connected &= previous->to == e.from && e.from != VK_IMAGE_LAYOUT_UNDEFINED &&
                                         previous->dstStage && previous->dstAccess &&
                                         (previous->dstStage & e.srcStage) == previous->dstStage &&
                                         (previous->dstAccess & e.srcAccess) == previous->dstAccess;
                        previous = &e;
                    }
                    ++d.candidates;
                    d.barrier = _byEvent[it->index];
                    if (matches(e, d.hazard, src, dst))
                    {
                        d.result = Verdict::Direct;
                        return;
                    }
                    d.result = d.candidates > 1 ? Verdict::Chain : Verdict::Scope;
                }
            };
            consider(local);
            // A render target can go through a sampled layout between two writes.
            if (d.result == Verdict::Chain && connected && previous && !limited)
            {
                auto endpoints = f.events[barriers[firstImage].event];
                endpoints.dstStage = previous->dstStage;
                endpoints.dstAccess = previous->dstAccess;
                if (matches(endpoints, d.hazard, src, dst))
                {
                    d.result = Verdict::Linked;
                    d.firstBarrier = firstImage;
                }
            }
            if (d.result != Verdict::Direct && d.result != Verdict::Linked && !limited)
                consider(f.global);
            // One row for a contiguous mip chain only when coverage and both accesses agree.
            if (!limited && item.image && !dependencies.empty())
            {
                auto& p = dependencies.back();
                const auto delta = uint64_t(p.levels) << 32;
                if (p.name == d.name && p.producer == d.producer && p.consumer == d.consumer &&
                    p.hazard == d.hazard && p.result == d.result && p.barrier == d.barrier &&
                    p.firstBarrier == d.firstBarrier && p.candidates == d.candidates &&
                    p.first + delta == d.first && p.end + delta == d.end)
                {
                    ++p.levels;
                    return;
                }
            }
            if (limited || dependencies.size() == limit)
            {
                limited = true;
                return;
            }
            if (d.result == Verdict::Direct)
                ++barriers[d.barrier].matches;
            else if (d.result == Verdict::Linked)
                ++linked;
            else
                ++review;
            dependencies.push_back(std::move(d));
        }
    };
} // namespace Eugenix::Vulkan
