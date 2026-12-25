#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // A single queue, whole buffers and at most one writable image per pass.
    // Version 0 imports an image. Versions after the first preserve the previous
    // contents (attachment LOAD or an in-place storage image update).
    template<class Operation>
    class RenderGraphCompiler
    {
      public:
        using Image = size_t;
        enum class Kind { Graphics, Compute, Copy, Host };
        enum class Import { None, Sampled, Attachment };
        static constexpr size_t maxInputs = 6; // Fullscreen texture bindings.
        struct Version
        {
            Image image{};
            size_t number = 1;
            auto operator<=>(const Version&) const = default;
        };

        static constexpr Version noImage{SIZE_MAX, 0};

        // Use synchronization2 masks directly. One use combines all roles of a physical
        // buffer within a pass (e.g. indirect arguments and mesh shader storage).
        struct BufferScope
        {
            VkPipelineStageFlags2 stages{};
            VkAccessFlags2 access{};

            static constexpr VkAccessFlags2 readMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_HOST_READ_BIT;
            static constexpr VkAccessFlags2 writeMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;

            bool valid() const { return stages && access && !(access & ~(readMask | writeMask)); }
            bool writes() const { return access & writeMask; }
            bool reads() const { return access & readMask; }
            bool operator==(const BufferScope&) const = default;

            void include(BufferScope other)
            {
                stages |= other.stages;
                access |= other.access;
            }
        };

        struct BufferUse
        {
            size_t slot, version;
            BufferScope scope;
        };

        struct BufferBarrier
        {
            size_t slot;
            BufferScope src, dst;
        };

        struct Pass
        {
            Operation op;
            Version output;
            std::vector<Version> inputs;
            bool checkpoint{};
            Kind kind = Kind::Graphics;
            std::vector<BufferUse> buffers;
            bool sideEffect{}; // External draw, readback or another root without an exported image.
        };

        struct Step
        {
            Pass pass;
            std::vector<size_t> predecessors; // Indices in the compiled plan.
            std::vector<Image> sampleBefore, sampleAfter;
            std::vector<BufferBarrier> bufferBefore;

            bool compute() const { return pass.kind == Kind::Compute; }
            bool load() const { return !compute() && pass.output.number > 1; }
            bool updateStorage() const { return compute() && pass.output.number > 1; }
            VkImageLayout outputLayout() const
            {
                return compute() ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
        };

        struct Interval
        {
            size_t first = SIZE_MAX, last{};
            bool exported{};
        };

        struct Plan
        {
            std::vector<Image> sampleImports;
            std::vector<Step> steps;
            std::vector<Interval> intervals, bufferIntervals;
            size_t bufferBarriers{};
            size_t culled{}, edges{}, transitions{};
        };

        explicit RenderGraphCompiler(size_t images, size_t buffers = 0)
            : _imported(images), _buffers(buffers) {}

        // Version zero belongs to the caller. An empty scope denotes an already visible input.
        Result<> importBuffer(size_t slot, BufferScope previous = {})
        {
            if (slot >= _buffers.size() || _buffers[slot] || (previous != BufferScope{} && !previous.valid()))
                return fail(ErrorKind::Initialization, "Invalid graph buffer import");
            _buffers[slot] = previous;
            return {};
        }

        Result<> importImage(Image image, Import usage = Import::Sampled)
        {
            if (image >= _imported.size() || usage == Import::None || _imported[image] != Import::None)
                return fail(ErrorKind::Initialization, "Invalid graph import");
            _imported[image] = usage;
            return {};
        }

        void add(Pass pass) { _passes.push_back(std::move(pass)); }

        Result<Plan> compile(std::initializer_list<Image> exports) const
        {
            using BufferVersion = std::pair<size_t, size_t>;
            std::map<BufferVersion, size_t> bufferWriters;
            std::map<Version, size_t> writers;
            std::vector<size_t> latest(_imported.size());
            for (size_t i = 0; i < _passes.size(); ++i)
            {
                std::set<size_t> seen;
                for (const auto& use : _passes[i].buffers)
                {
                    if (use.slot >= _buffers.size() || !seen.insert(use.slot).second ||
                        !use.scope.valid())
                        return fail(ErrorKind::Initialization, "Invalid or duplicate buffer use");
                    if (use.scope.writes() && (!use.version ||
                        !bufferWriters.emplace(BufferVersion{use.slot, use.version}, i).second))
                        return fail(ErrorKind::Initialization, "Invalid or duplicate buffer writer");
                }
                const auto out = _passes[i].output;
                if (_passes[i].inputs.size() > maxInputs)
                    return fail(ErrorKind::Initialization, "Too many sampled inputs for a graph pass");
                if (out == noImage)
                    continue;
                if (out.image >= _imported.size() || _imported[out.image] != Import::None || !out.number)
                    return fail(ErrorKind::Initialization, "Invalid graph output or write to an import");
                if (!writers.emplace(out, i).second)
                    return fail(ErrorKind::Initialization, "Multiple writers for one image version");
                latest[out.image] = std::max(latest[out.image], out.number);
            }

            std::vector<std::set<size_t>> dependencies(_passes.size());
            for (size_t i = 0; i < _passes.size(); ++i)
            {
                const auto& pass = _passes[i];
                const auto out = pass.output;
                for (const auto& use : pass.buffers)
                {
                    const bool write = use.scope.writes();
                    const auto version = use.version - size_t(write);
                    if (!version)
                    {
                        if (use.scope.reads() && !_buffers[use.slot])
                            return fail(ErrorKind::Initialization, "Missing imported buffer");
                        continue;
                    }
                    const auto producer = bufferWriters.find({use.slot, version});
                    if (producer == bufferWriters.end())
                        return fail(ErrorKind::Initialization, "Missing buffer version");
                    dependencies[i].insert(producer->second);
                }
                if (out.number > 1)
                {
                    const auto prev = writers.find({out.image, out.number - 1});
                    if (prev == writers.end())
                        return fail(ErrorKind::Initialization, "Missing prior image version for read-modify-write");
                    dependencies[i].insert(prev->second);
                }
                for (auto input : pass.inputs)
                {
                    if (input.image >= _imported.size() || input.image == out.image)
                        return fail(ErrorKind::Initialization, "Invalid input or attachment feedback loop");
                    if (!input.number && _imported[input.image] != Import::None)
                        continue;
                    const auto producer = writers.find(input);
                    if (producer == writers.end())
                        return fail(ErrorKind::Initialization, "Sampled image has no producer");
                    dependencies[i].insert(producer->second);
                }
            }

            // Follow data dependencies first. A dead consumer must not keep an old version live.
            Plan plan;
            plan.intervals.resize(_imported.size());
            plan.bufferIntervals.resize(_buffers.size());
            std::vector<size_t> pending;
            for (size_t i = 0; i < _passes.size(); ++i)
                if (_passes[i].sideEffect)
                    pending.push_back(i);
            if (pending.empty() && !exports.size())
                return fail(ErrorKind::Initialization, "Graph has no outputs");
            for (Image image : exports)
            {
                if (image >= latest.size() || !latest[image])
                    return fail(ErrorKind::Initialization, "Missing graph export");
                plan.intervals[image].exported = true;
                pending.push_back(writers.at({image, latest[image]}));
            }
            std::set<size_t> live;
            while (!pending.empty())
            {
                const auto id = pending.back();
                pending.pop_back();
                if (live.insert(id).second)
                    pending.insert(pending.end(), dependencies[id].begin(), dependencies[id].end());
            }
            plan.culled = _passes.size() - live.size();

            // Finish all reads of a physical slot before the next pass updates it.
            for (auto id : live)
                for (auto input : _passes[id].inputs)
                {
                    const auto next = writers.find({input.image, input.number + 1});
                    if (next != writers.end() && live.contains(next->second))
                        dependencies[next->second].insert(id);
                }

            for (auto id : live)
                for (const auto& use : _passes[id].buffers)
                    if (!use.scope.writes())
                    {
                        const auto next = bufferWriters.find({use.slot, use.version + 1});
                        if (next != bufferWriters.end() && live.contains(next->second))
                            dependencies[next->second].insert(id);
                    }

            // Track all readers since the last write. A subsequent overwrite must wait
            // for each of them, including indirect fetch and mesh/task shader reads.
            struct State { BufferScope writer, readers, lastRead; };
            std::vector<State> states(_buffers.size());
            for (size_t i = 0; i < _buffers.size(); ++i)
                if (_buffers[i])
                    states[i].writer = *_buffers[i];

            // Stable topological order keeps independent passes in declaration order.
            std::vector<size_t> order(_passes.size(), SIZE_MAX);
            std::set<Image> dirty;
            std::vector<size_t> written(_imported.size());
            while (!live.empty())
            {
                const auto ready = std::ranges::find_if(live, [&](size_t id)
                {
                    return std::ranges::all_of(dependencies[id], [&](size_t dep) { return order[dep] != SIZE_MAX; });
                });
                if (ready == live.end())
                    return fail(ErrorKind::Initialization, "Cyclic render graph dependencies");
                const size_t id = *ready, index = plan.steps.size();
                live.erase(ready);
                order[id] = index;
                auto& step = plan.steps.emplace_back();
                step.pass = _passes[id];
                for (size_t dep : dependencies[id])
                    step.predecessors.push_back(order[dep]);
                plan.edges += step.predecessors.size();

                for (const auto& buffer : step.pass.buffers)
                {
                    auto& interval = plan.bufferIntervals[buffer.slot];
                    interval.first = std::min(interval.first, index);
                    interval.last = index;
                    auto& state = states[buffer.slot];
                    auto src = state.writer;
                    if (buffer.scope.writes())
                    {
                        src.include(state.readers);
                        // Partial writes can leave earlier data live (mesh counters and headers).
                        state.writer.include(buffer.scope);
                        state.readers = state.lastRead = {};
                    }
                    else
                    {
                        // Repeated reads with the same scope already see this version.
                        if (state.lastRead == buffer.scope)
                            continue;
                        state.lastRead = buffer.scope;
                        state.readers.include(buffer.scope);
                    }
                    if (src.stages)
                        step.bufferBefore.push_back({buffer.slot, src, buffer.scope});
                }
                plan.bufferBarriers += step.bufferBefore.size();

                const auto use = [&](Image image)
                {
                    auto& interval = plan.intervals[image];
                    interval.first = std::min(interval.first, index);
                    interval.last = index;
                };
                for (auto input : step.pass.inputs)
                {
                    use(input.image);
                    if (dirty.erase(input.image))
                        step.sampleBefore.push_back(input.image);
                }
                if (step.pass.output != noImage)
                {
                    use(step.pass.output.image);
                    dirty.insert(step.pass.output.image);
                    written[step.pass.output.image] = step.pass.output.number;
                    ++plan.transitions;
                }
                // Publish completed writes before timestamps and at graph exit. Keep an
                // in-place compute chain in GENERAL across a timestamp. Each dispatch
                // still emits its output barrier, even for GENERAL -> GENERAL.
                if (step.pass.checkpoint || live.empty())
                {
                    for (auto it = dirty.begin(); it != dirty.end();)
                    {
                        const auto image = *it;
                        const auto next = writers.find({image, written[image] + 1});
                        if (next != writers.end() && live.contains(next->second) &&
                            _passes[next->second].kind == Kind::Compute)
                            ++it;
                        else
                        {
                            step.sampleAfter.push_back(image);
                            it = dirty.erase(it);
                        }
                    }
                }
                plan.transitions += step.sampleBefore.size() + step.sampleAfter.size();
            }
            // The producer publishes imported attachments before its timestamp. Sampled
            // imports (including previous-frame histories) already have the required layout.
            for (Image i = 0; i < _imported.size(); ++i)
                if (_imported[i] == Import::Attachment && plan.intervals[i].first != SIZE_MAX)
                    plan.sampleImports.push_back(i);
            plan.transitions += plan.sampleImports.size();
            return plan;
        }

      private:
        std::vector<Import> _imported;
        std::vector<std::optional<BufferScope>> _buffers;
        std::vector<Pass> _passes;
    };
} // namespace Eugenix::Vulkan
