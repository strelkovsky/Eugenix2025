#pragma once

#include "Render/Vulkan/RenderGraphCompiler.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct CullingGraph
    {
        enum Slot : size_t { Groups, Primitives, Commands, Gathered, Counters, EarlyCounters, Occluders, Readback, Count };
        enum class Action { DepthCull, DepthDraw, Cull, Gather, Draw, Parents, Copy, Host };
        enum class Stream { Single, Early, Late };
        struct Op
        {
            Action action;
            Stream stream = Stream::Single;
        };
        struct Key
        {
            bool bindless{}, hiz{}, temporal{}, parents{}, packed{}, mesh{}, task{}, triangleStats{}, ranges{};
            bool operator==(const Key&) const = default;
        };

        using Compiler = RenderGraphCompiler<Op>;
        using Scope = Compiler::BufferScope;
        using Use = Compiler::BufferUse;
        using Kind = Compiler::Kind;
        using Plan = Compiler::Plan;

        static constexpr Scope read{VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT};
        static constexpr Scope write{VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        static constexpr Scope update{read.stages, read.access | write.access};
        static constexpr Scope indirect{VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT};
        static constexpr Scope host{VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT};

        // BistroGather.comp starts with a uvec4 header, then two uvec4s for task
        // counters and two for triangle counters, followed by the visible list.
        static constexpr GraphBufferRange header{0, 16}, counters{16, 64}, visible{80, VK_WHOLE_SIZE};

        struct Sizes
        {
            VkDeviceSize commands{}, gathered{}, occluders{};
            VkBufferUsageFlags address{};
            bool operator==(const Sizes&) const = default;
        };

        static Result<Plan> compile(Key key, Sizes sizes)
        {
            if ((key.hiz && key.temporal) || ((key.hiz || key.temporal || key.mesh) && !key.bindless) ||
                ((key.task || key.triangleStats) && !key.mesh) || ((key.parents || key.packed) && !key.temporal))
                return fail(ErrorKind::Initialization, "Incompatible culling graph options");

            Compiler graph(0, Count);
            if (sizes.commands)
            {
                const auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                   VK_BUFFER_USAGE_TRANSFER_SRC_BIT | sizes.address;
                EX_TRY(graph.transientBuffer(Commands, sizes.commands, usage));
                if (key.bindless)
                    EX_TRY(graph.transientBuffer(Gathered, sizes.gathered, usage));
                if (key.hiz)
                    EX_TRY(graph.transientBuffer(Occluders, sizes.occluders, usage));
            }
            // Shared geometry can contain history from another frame slot. Other buffers
            // are private to the slot and are only reused after waiting for its fence.
            EX_TRY(graph.importBuffer(Groups, key.parents || key.packed ? update : Scope{}));
            EX_TRY(graph.importBuffer(Primitives, key.temporal && !key.packed ? update : Scope{}));
            const auto add = [&](Op op, Kind kind, std::vector<Use> uses, bool root = false)
            {
                graph.add({op, Compiler::noImage, {}, false, kind, std::move(uses), root});
            };

            if (key.hiz)
            {
                add({Action::DepthCull}, Kind::Compute, {{Groups, 0, read}, {Primitives, 0, read},
                    {Occluders, 1, write}, {EarlyCounters, 1, write}});
                add({Action::DepthDraw}, Kind::Graphics, {{Occluders, 1, indirect}}, true);
            }

            const bool copy = key.task || key.triangleStats;
            size_t groups = 0, commands = 0, gathered = 0, statistics = 1;
            const auto stream = [&](Stream part)
            {
                const bool late = part == Stream::Late;
                if (late && key.parents)
                    add({Action::Parents, part}, Kind::Compute, {{Groups, ++groups, update}});
                const bool inlineHistory = late && !key.packed;
                if (late && key.packed)
                    ++groups;
                add({Action::Cull, part}, Kind::Compute,
                    {{Groups, groups, late && key.packed ? update : read},
                     {Primitives, size_t(inlineHistory), inlineHistory ? update : read},
                     {Commands, ++commands, write}, {part == Stream::Early ? EarlyCounters : Counters, 1, write}});
                if (key.mesh && key.ranges)
                {
                    // Early/single clears both counter sets. Late preserves them.
                    ++gathered;
                    std::vector<Use> gather{{Groups, groups, read}, {Commands, commands, read},
                                            {Gathered, gathered, write, header}, {Gathered, gathered, write, visible}};
                    if (!late)
                        gather.push_back({Gathered, statistics, write, counters});
                    add({Action::Gather, part}, Kind::Compute, std::move(gather));

                    const Scope list{key.task ? VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT :
                                                VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, read.access};
                    Scope fetch = indirect;
                    fetch.include(list);
                    std::vector<Use> draw{{Gathered, gathered, fetch, header}, {Gathered, gathered, list, visible}};
                    if (copy)
                    {
                        Scope atomic{};
                        if (key.task)
                            atomic.include({VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT, update.access});
                        if (key.triangleStats)
                            atomic.include({VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, update.access});
                        draw.push_back({Gathered, ++statistics, atomic, counters});
                    }
                    add({Action::Draw, part}, Kind::Graphics, std::move(draw), true);
                    return;
                }
                if (key.bindless)
                    add({Action::Gather, part}, Kind::Compute,
                        {{Groups, groups, read}, {Commands, commands, read}, {Gathered, ++gathered, write}});

                Scope draw = indirect;
                if (key.mesh)
                {
                    draw.include({VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, read.access});
                    if (key.task)
                        draw.include({VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT, update.access});
                    if (key.triangleStats)
                        draw.include({VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, update.access});
                    if (copy)
                        ++gathered; // Task/mesh shaders update counters inside the indirect stream.
                }
                add({Action::Draw, part}, Kind::Graphics,
                    {{key.bindless ? Gathered : Commands, key.bindless ? gathered : commands, draw}}, true);
            };
            if (key.temporal)
                stream(Stream::Early);
            stream(key.temporal ? Stream::Late : Stream::Single);

            std::vector<Use> results{{Counters, 1, host}};
            if (key.temporal || key.hiz)
                results.push_back({EarlyCounters, 1, host});
            if (copy)
            {
                add({Action::Copy}, Kind::Copy,
                    {{Gathered, key.ranges ? statistics : gathered,
                      {VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT}, key.ranges ? counters : GraphBufferRange{}},
                     {Readback, 1, {VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT}}});
                results.push_back({Readback, 1, host});
            }
            add({Action::Host}, Kind::Host, std::move(results), true);
            return graph.compile({});
        }

        static Result<Plan> compile(Key key) { return compile(key, {}); }

        static const char* name(Action action)
        {
            switch (action)
            {
                case Action::DepthCull: return "Depth cull";
                case Action::DepthDraw: return "Depth draw";
                case Action::Cull: return "Cull";
                case Action::Gather: return "Gather";
                case Action::Draw: return "Indirect draw";
                case Action::Parents: return "Parent Hi-Z";
                case Action::Copy: return "Counter copy";
                case Action::Host: return "Host read";
            }
            return "?";
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
