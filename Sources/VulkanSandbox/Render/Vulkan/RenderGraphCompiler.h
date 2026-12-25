#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include "GraphBufferAllocation.h"

namespace Eugenix::Vulkan
{
    // A slot maps one or two logical images to one allocation in TransientImagePool.
    // The owner always writes first. Both images start with discarded contents.
    struct GraphTransientSlot
    {
        size_t owner;
        VkExtent2D extent;
        VkFormat format;
        size_t alias = SIZE_MAX;
    };

    // A single queue, disjoint byte ranges and one writable image view per pass.
    // Version 0 imports an image. Versions after the first preserve the previous
    // contents unless the pass explicitly discards them after the last reader.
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
            GraphImageRange range{};
            auto operator<=>(const Version&) const = default;
        };

        static constexpr Version noImage{SIZE_MAX, 0};

        // Use synchronization2 masks directly. One use combines all roles of an
        // overlapping byte range within a pass (e.g. indirect arguments and mesh shader storage).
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
            GraphBufferRange range{};
        };

        struct BufferBarrier
        {
            size_t slot;
            BufferScope src, dst;
            GraphBufferRange range{};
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
            bool discard{}; // Overwrite a reused slot while retaining version ordering.
        };

        struct Step
        {
            Pass pass;
            std::vector<size_t> predecessors; // Indices in the compiled plan.
            std::vector<GraphImageSlice> sampleBefore, sampleAfter;
            std::vector<BufferBarrier> bufferBefore;

            bool compute() const { return pass.kind == Kind::Compute; }
            bool load() const { return !compute() && !pass.discard && pass.output.number > 1; }
            bool updateStorage() const { return compute() && !pass.discard && pass.output.number > 1; }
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

        struct BufferInterval : Interval
        {
            GraphBufferRange range;
            BufferScope scope;
        };

        using BufferKey = std::pair<size_t, VkDeviceSize>; // Slot and first byte of a partition.

        struct Plan
        {
            std::vector<GraphImageSlice> sampleImports;
            std::vector<Step> steps;
            std::vector<Operation> skipped; // Original order, for graph diagnostics.
            std::vector<GraphTransientSlot> transients;
            std::vector<GraphTransientBuffer> transientBuffers;
            std::vector<Interval> intervals, bufferIntervals;
            std::map<GraphImageSlice, Interval> slices;
            std::map<BufferKey, BufferInterval> segments;
            size_t bufferBarriers{};
            size_t culled{}, edges{}, transitions{};
        };

        explicit RenderGraphCompiler(size_t images, size_t buffers = 0)
            : _imported(images), _shapes(images), _sizes(buffers, VK_WHOLE_SIZE), _buffers(buffers) {}

        Result<> describeImage(Image image, uint32_t levels, uint32_t layers)
        {
            if (image >= _shapes.size() || !levels || levels > 32 || !layers || layers == VK_REMAINING_ARRAY_LAYERS)
                return fail(ErrorKind::Initialization, "Invalid image dimensions");
            _shapes[image] = {levels, layers};
            return {};
        }

        Result<> describeBuffer(size_t slot, VkDeviceSize bytes)
        {
            if (slot >= _sizes.size() || !bytes || bytes == VK_WHOLE_SIZE || _transientBuffers.contains(slot))
                return fail(ErrorKind::Initialization, "Invalid buffer size");
            _sizes[slot] = bytes;
            return {};
        }

        Result<> transientBuffer(size_t slot, VkDeviceSize bytes, VkBufferUsageFlags usage)
        {
            constexpr auto allowed = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                     VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                     VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            if (slot >= _buffers.size() || _buffers[slot] || !usage || (usage & ~allowed))
                return fail(ErrorKind::Initialization, "Invalid graph transient buffer");
            EX_TRY(describeBuffer(slot, bytes));
            _transientBuffers.emplace(slot, usage);
            return {};
        }

        // Version zero belongs to the caller. An empty scope denotes an already visible input.
        Result<> importBuffer(size_t slot, BufferScope previous = {})
        {
            if (slot >= _buffers.size() || _buffers[slot] || _transientBuffers.contains(slot) || (previous != BufferScope{} && !previous.valid()))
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

        // Opt in only for graph-local, fully overwritten 2D color/storage images.
        Result<> transientImage(Image image, VkExtent2D extent, VkFormat format)
        {
            if (image >= _shapes.size() || !extent.width || !extent.height ||
                (format != VK_FORMAT_R16G16B16A16_SFLOAT && format != VK_FORMAT_R32_SFLOAT) ||
                !_transients.emplace(image, GraphTransientSlot{image, extent, format}).second)
                return fail(ErrorKind::Initialization, "Invalid graph transient image");
            return {};
        }

        void add(Pass pass) { _passes.push_back(std::move(pass)); }

        Result<Plan> compile(std::initializer_list<Image> exports) const
        {
            using BufferVersion = std::pair<BufferKey, size_t>;
            using ImageVersion = std::pair<GraphImageSlice, size_t>;
            struct Accesses
            {
                std::vector<ImageVersion> inputs;
                std::vector<GraphImageSlice> outputs;
                std::vector<BufferUse> buffers;
            };
            std::vector<Accesses> accesses(_passes.size());
            std::map<BufferVersion, size_t> bufferWriters;
            std::map<ImageVersion, size_t> writers;
            std::map<GraphImageSlice, size_t> latest;
            std::vector<GraphBufferPartition> partitions;
            for (auto size : _sizes)
                partitions.emplace_back(size);
            for (const auto& pass : _passes)
                for (const auto& use : pass.buffers)
                    if (use.slot >= partitions.size() || !use.scope.valid() || !partitions[use.slot].add(use.range))
                        return fail(ErrorKind::Initialization, "Invalid buffer scope or range");

            for (size_t i = 0; i < _passes.size(); ++i)
            {
                auto& view = accesses[i];
                const auto& pass = _passes[i];
                for (const auto& use : pass.buffers)
                    partitions[use.slot].visit(use.range, [&](GraphBufferRange range)
                    {
                        view.buffers.push_back({use.slot, use.version, use.scope, range});
                    });
                std::set<BufferKey> seen;
                for (const auto& use : view.buffers)
                {
                    const BufferKey key{use.slot, use.range.offset};
                    if (!seen.insert(key).second)
                        return fail(ErrorKind::Initialization, "Overlapping buffer uses in one pass");
                    if (use.scope.writes() && (!use.version ||
                        !bufferWriters.emplace(BufferVersion{key, use.version}, i).second))
                        return fail(ErrorKind::Initialization, "Invalid or duplicate buffer writer");
                }

                if (pass.inputs.size() > maxInputs)
                    return fail(ErrorKind::Initialization, "Too many sampled inputs for a graph pass");
                for (const auto& input : pass.inputs)
                    if (input.image >= _shapes.size() || !_shapes[input.image].visit(input.image, input.range,
                        [&](GraphImageSlice slice) { view.inputs.emplace_back(slice, input.number); }))
                        return fail(ErrorKind::Initialization, "Invalid sampled image range");

                const auto out = pass.output;
                if (out == noImage)
                    continue;
                if (out.image >= _imported.size() || _imported[out.image] != Import::None || !out.number ||
                    !_shapes[out.image].visit(out.image, out.range,
                        [&](GraphImageSlice slice) { view.outputs.push_back(slice); }))
                    return fail(ErrorKind::Initialization, "Invalid graph output or write to an import");
                for (auto slice : view.outputs)
                {
                    if (!writers.emplace(ImageVersion{slice, out.number}, i).second)
                        return fail(ErrorKind::Initialization, "Multiple writers for one image slice version");
                    latest[slice] = std::max(latest[slice], out.number);
                }
            }

            std::vector<std::set<size_t>> dependencies(_passes.size());
            for (size_t i = 0; i < _passes.size(); ++i)
            {
                const auto& view = accesses[i];
                const auto out = _passes[i].output;
                for (const auto& use : view.buffers)
                {
                    const bool write = use.scope.writes();
                    const auto version = use.version - size_t(write);
                    if (!version)
                    {
                        if (use.scope.reads() && !_buffers[use.slot])
                            return fail(ErrorKind::Initialization, "Missing imported buffer");
                        continue;
                    }
                    const auto producer = bufferWriters.find({{use.slot, use.range.offset}, version});
                    if (producer == bufferWriters.end())
                        return fail(ErrorKind::Initialization, "Missing buffer version");
                    dependencies[i].insert(producer->second);
                }
                if (out.number > 1)
                    for (auto slice : view.outputs)
                    {
                        const auto prev = writers.find({slice, out.number - 1});
                        if (prev == writers.end())
                            return fail(ErrorKind::Initialization, "Missing prior image slice version");
                        // A full overwrite needs ordering, but does not consume the old pixels.
                        if (!_passes[i].discard)
                            dependencies[i].insert(prev->second);
                    }
                for (auto [slice, version] : view.inputs)
                {
                    if (std::ranges::binary_search(view.outputs, slice))
                        return fail(ErrorKind::Initialization, "Overlapping sampled and writable image views");
                    if (!version && _imported[slice.image] != Import::None)
                        continue;
                    const auto producer = writers.find({slice, version});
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
                if (image >= _shapes.size())
                    return fail(ErrorKind::Initialization, "Invalid graph export");
                plan.intervals[image].exported = true;
                bool missing = false;
                _shapes[image].visit(image, {}, [&](GraphImageSlice slice)
                {
                    const auto version = latest.find(slice);
                    if (version == latest.end())
                    {
                        missing = true;
                        return;
                    }
                    plan.slices[slice].exported = true;
                    pending.push_back(writers.at({slice, version->second}));
                });
                if (missing)
                    return fail(ErrorKind::Initialization, "Incomplete image export");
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

            for (size_t i = 0; i < _passes.size(); ++i)
                if (!live.contains(i))
                    plan.skipped.push_back(_passes[i].op);

            // Compute storage hazards only among surviving versions. A discarded writer
            // can disappear between a live writer, its readers and a later replacement.
            std::erase_if(writers, [&](const auto& entry) { return !live.contains(entry.second); });
            for (auto it = writers.begin(); it != writers.end(); ++it)
            {
                const auto next = std::next(it);
                if (next != writers.end() && next->first.first == it->first.first)
                    dependencies[next->second].insert(it->second);
            }
            for (auto id : live)
                for (auto [slice, version] : accesses[id].inputs)
                {
                    const auto next = writers.upper_bound({slice, version});
                    if (next != writers.end() && next->first.first == slice)
                        dependencies[next->second].insert(id);
                }

            for (auto id : live)
                for (const auto& use : accesses[id].buffers)
                    if (!use.scope.writes())
                    {
                        const auto next = bufferWriters.find({{use.slot, use.range.offset}, use.version + 1});
                        if (next != bufferWriters.end() && live.contains(next->second))
                            dependencies[next->second].insert(id);
                    }

            // Track all readers since the last write. A subsequent overwrite must wait
            // for each of them, including indirect fetch and mesh/task shader reads.
            struct State { BufferScope writer, readers, lastRead; };
            std::map<BufferKey, State> states;

            // Stable topological order keeps independent passes in declaration order.
            std::vector<size_t> order(_passes.size(), SIZE_MAX);
            std::map<GraphImageSlice, size_t> dirty;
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

                const auto touch = [index](Interval& interval)
                {
                    interval.first = std::min(interval.first, index);
                    interval.last = index;
                };
                for (const auto& buffer : accesses[id].buffers)
                {
                    const BufferKey key{buffer.slot, buffer.range.offset};
                    touch(plan.bufferIntervals[buffer.slot]);
                    auto& segment = plan.segments[key];
                    touch(segment);
                    segment.range = buffer.range;
                    segment.scope.include(buffer.scope);
                    auto [it, first] = states.try_emplace(key);
                    auto& state = it->second;
                    if (first && _buffers[buffer.slot])
                        state.writer = *_buffers[buffer.slot];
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
                    {
                        auto& barriers = step.bufferBefore;
                        if (!barriers.empty())
                        {
                            auto& last = barriers.back();
                            if (last.slot == buffer.slot && last.src == src && last.dst == buffer.scope &&
                                last.range.end(VK_WHOLE_SIZE) == buffer.range.offset)
                            {
                                last.range.bytes = buffer.range.bytes == VK_WHOLE_SIZE ? VK_WHOLE_SIZE :
                                                   last.range.bytes + buffer.range.bytes;
                                continue;
                            }
                        }
                        barriers.push_back({buffer.slot, src, buffer.scope, buffer.range});
                    }
                }
                plan.bufferBarriers += step.bufferBefore.size();

                for (auto [slice, version] : accesses[id].inputs)
                {
                    touch(plan.intervals[slice.image]);
                    touch(plan.slices[slice]);
                    if (dirty.erase(slice))
                        step.sampleBefore.push_back(slice);
                }
                for (auto slice : accesses[id].outputs)
                {
                    touch(plan.intervals[slice.image]);
                    touch(plan.slices[slice]);
                    dirty[slice] = step.pass.output.number;
                }
                plan.transitions += !accesses[id].outputs.empty();
                // Publish completed writes before timestamps and at graph exit. Keep an
                // in-place compute chain in GENERAL across a timestamp. Each dispatch
                // still emits its output barrier, even for GENERAL -> GENERAL.
                if (step.pass.checkpoint || live.empty())
                {
                    for (auto it = dirty.begin(); it != dirty.end();)
                    {
                        const auto next = writers.upper_bound({it->first, it->second});
                        if (next != writers.end() && next->first.first == it->first && live.contains(next->second) &&
                            _passes[next->second].kind == Kind::Compute)
                            ++it;
                        else
                        {
                            // A deferred layout transition still touches the allocation.
                            touch(plan.intervals[it->first.image]);
                            touch(plan.slices[it->first]);
                            step.sampleAfter.push_back(it->first);
                            it = dirty.erase(it);
                        }
                    }
                }
                plan.transitions += step.sampleBefore.size() + step.sampleAfter.size();
            }
            // The producer publishes imported attachments before its timestamp. Sampled
            // imports (including previous-frame histories) already have the required layout.
            for (const auto& [slice, interval] : plan.slices)
                if (_imported[slice.image] == Import::Attachment && interval.first != SIZE_MAX)
                    plan.sampleImports.push_back(slice);
            plan.transitions += plan.sampleImports.size();
            EX_TRY(planTransientBuffers(plan));
            EX_TRY(planTransients(plan));
            return plan;
        }

      private:
        Result<> planTransientBuffers(Plan& plan) const
        {
            for (const auto& [slot, usage] : _transientBuffers)
            {
                if (plan.bufferIntervals[slot].first == SIZE_MAX)
                    continue;
                GraphTransientBuffer buffer{slot, _sizes[slot], usage};
                auto it = plan.segments.lower_bound({slot, 0});
                for (; it != plan.segments.end() && it->first.first == slot; ++it)
                {
                    const auto& life = it->second;
                    const GraphTransientBuffer::Segment part{life.range, life.first, life.last,
                                                               life.scope.stages, life.scope.access};
                    if ((part.access & VK_ACCESS_2_HOST_READ_BIT) ||
                        ((part.access & (VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT)) &&
                         !(usage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) ||
                        ((part.access & VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT) && !(usage & VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)) ||
                        ((part.access & VK_ACCESS_2_TRANSFER_READ_BIT) && !(usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) ||
                        ((part.access & VK_ACCESS_2_TRANSFER_WRITE_BIT) && !(usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT)))
                        return fail(ErrorKind::Initialization, "Incompatible transient buffer access");
                    buffer.segments.push_back(part);
                }
                plan.transientBuffers.push_back(std::move(buffer));
            }
            return {};
        }

        std::map<size_t, VkBufferUsageFlags> _transientBuffers;

        Result<> planTransients(Plan& plan) const
        {
            std::vector<GraphTransientSlot> live;
            for (const auto& [image, request] : _transients)
            {
                const auto& life = plan.intervals[image];
                if (_imported[image] != Import::None || life.exported ||
                    _shapes[image].levels != 1 || _shapes[image].layers != 1)
                    return fail(ErrorKind::Initialization, "Transient images must be local single-view targets");
                if (life.first != SIZE_MAX)
                    live.push_back(request);
            }

            // Use the final schedule, after dead passes and deferred barriers. Intervals
            // are inclusive: a pass sampling A and writing B needs both allocations.
            std::ranges::sort(live, {}, [&](const auto& image)
            {
                return std::pair{plan.intervals[image.owner].first, image.owner};
            });
            for (const auto& image : live)
            {
                const auto free = std::ranges::find_if(plan.transients, [&](const auto& slot)
                {
                    return slot.alias == SIZE_MAX && slot.format == image.format &&
                           slot.extent.width == image.extent.width && slot.extent.height == image.extent.height &&
                           plan.intervals[slot.owner].last < plan.intervals[image.owner].first;
                });
                if (free == plan.transients.end())
                    plan.transients.push_back(image);
                else
                    free->alias = image.owner;
            }
            return {};
        }

        std::map<Image, GraphTransientSlot> _transients;
        std::vector<Import> _imported;
        std::vector<GraphImageShape> _shapes;
        std::vector<VkDeviceSize> _sizes;
        std::vector<std::optional<BufferScope>> _buffers;
        std::vector<Pass> _passes;
    };
} // namespace Eugenix::Vulkan
