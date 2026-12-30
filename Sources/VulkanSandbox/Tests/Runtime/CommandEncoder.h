#pragma once

#include "../DrawTrace.h"
#include "../RenderStats.h"
#include "Render/Vulkan/CommandState.h"
#include <cassert>

namespace Eugenix::Vulkan
{
    // One recording of the sample's primary command buffer. The frame owns all Vulkan handles.
    template <class Inspector> class CommandEncoder
    {
      public:
        CommandEncoder(RenderStats& stats, Inspector& passes, Pipelines::Catalog& catalog)
            : _stats(stats), _passes(passes), _catalog(catalog) {}

        CommandEncoder(const CommandEncoder&) = delete;
        CommandEncoder& operator=(const CommandEncoder&) = delete;

        [[nodiscard]] Status record(VkCommandBuffer commands, bool cacheBindings, auto&& encode)
        {
            if (!commands || _cmd)
                return fail(ErrorKind::InvalidState, "Invalid or nested command recording");

            _cmd = commands;
            _state = {};
            _state.stats.enabled = cacheBindings;
            _topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            auto result = encode();
            _stats.bindings = _state.stats;
            _cmd = {};
            return result;
        }

        VkCommandBuffer commands() const
        {
            assert(_cmd);
            return _cmd;
        }

        void bindGraphics(VkPipeline pipeline, VkPrimitiveTopology topology)
        {
            _topology = topology;
            bindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        }

        void bindCompute(VkPipeline pipeline)
        {
            bindPipeline(VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        }

        void bindVertex(uint32_t slot, VkBuffer buffer, VkDeviceSize offset = 0)
        {
            _passes.buffer(buffer);
            _passes.calls.vertex(slot, buffer, offset);
            if (_state.vertex(slot, buffer, offset))
                vkCmdBindVertexBuffers(commands(), slot, 1, &buffer, &offset);
        }

        void bindIndex(VkBuffer buffer, VkIndexType type, VkDeviceSize offset = 0)
        {
            _passes.buffer(buffer);
            _passes.calls.index(buffer, offset, type);
            if (_state.index(buffer, offset, type))
                vkCmdBindIndexBuffer(commands(), buffer, offset, type);
        }

        void draw(uint32_t count, uint32_t instances = 1, uint32_t first = 0, uint32_t firstInstance = 0)
        {
            _passes.calls.record(_catalog, {DrawTrace::Kind::Draw, count, instances, first, firstInstance});
            vkCmdDraw(commands(), count, instances, first, firstInstance);
            _stats.draw(count, instances, _topology);
        }

        void drawIndexed(uint32_t count, uint32_t instances = 1, uint32_t first = 0,
                         int32_t base = 0, uint32_t firstInstance = 0)
        {
            _passes.calls.record(_catalog, {DrawTrace::Kind::Indexed, count, instances, first, firstInstance, base});
            vkCmdDrawIndexed(commands(), count, instances, first, base, firstInstance);
            _stats.draw(count, instances, _topology);
        }

        void drawIndexedIndirect(VkBuffer args, VkDeviceSize offset, uint32_t count, uint32_t stride)
        {
            indirect({.kind = DrawTrace::Kind::Indirect, .count = count, .stride = stride, .offset = offset}, args);
            vkCmdDrawIndexedIndirect(commands(), args, offset, count, stride);
        }

        void drawIndexedIndirectCount(VkBuffer args, VkDeviceSize offset, VkBuffer counter,
                                      VkDeviceSize countOffset, uint32_t capacity, uint32_t stride)
        {
            indirect({.kind = DrawTrace::Kind::Count, .count = capacity, .stride = stride,
                      .offset = offset, .countOffset = countOffset}, args, counter);
            vkCmdDrawIndexedIndirectCount(commands(), args, offset, counter, countOffset, capacity, stride);
        }

        void drawMeshTasksIndirect(PFN_vkCmdDrawMeshTasksIndirectEXT drawMesh, VkBuffer args,
                                   VkDeviceSize offset, uint32_t count, uint32_t stride)
        {
            indirect({.kind = DrawTrace::Kind::Mesh, .count = count, .stride = stride, .offset = offset}, args);
            drawMesh(commands(), args, offset, count, stride);
        }

        void dispatch(uint32_t x, uint32_t y, uint32_t z)
        {
            _passes.calls.record(_catalog, {.kind = DrawTrace::Kind::Dispatch, .groups = {x, y, z}});
            vkCmdDispatch(commands(), x, y, z);
            ++_stats.dispatches;
        }

      private:
        void bindPipeline(VkPipelineBindPoint point, VkPipeline pipeline)
        {
            // Trace every logical bind, including cache hits with different descriptors.
            _passes.calls.bind(_catalog, pipeline);
            if (_state.pipeline(point, pipeline))
            {
                vkCmdBindPipeline(commands(), point, pipeline);
                _catalog.bound(pipeline);
            }
        }

        void indirect(DrawTrace::Command command, VkBuffer args, VkBuffer counter = {})
        {
            _passes.buffer(args);
            if (counter)
                _passes.buffer(counter);
            _passes.calls.record(_catalog, command, args, counter);
            // Capacity is not geometry. The sample accounts for actual draws after readback.
            ++_stats.drawCalls;
        }

        RenderStats& _stats;
        Inspector& _passes;
        Pipelines::Catalog& _catalog;
        VkCommandBuffer _cmd{};
        CommandState _state;
        VkPrimitiveTopology _topology{};
    };
}
