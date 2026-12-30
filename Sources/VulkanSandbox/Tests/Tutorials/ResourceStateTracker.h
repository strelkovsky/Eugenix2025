#pragma once

#include "PassBindings.h"
#include "Render/Vulkan/BarrierEncoder.h"
#include "Render/Vulkan/GraphImageLayouts.h"
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // Per-recording policy and scratch storage. Physical layouts stay on the textures,
    // including when a graph plan is reused with new bindings or a different frame slot.
    class ResourceStateTracker
    {
      public:
        void beginFrame(BarrierMode mode, bool batch)
        {
            _mode = mode;
            _batch = batch;
            _firstDispatch = true;
        }

        void beforeCompute(VkCommandBuffer cmd, std::source_location origin = std::source_location::current())
        {
            if (!_firstDispatch)
                return;
            // A previous draw may still be reading persistent simulation buffers on this queue.
            BarrierEncoder(cmd).memory(allStages, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                       VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT, origin);
            _firstDispatch = false;
        }

        void afterCompute(VkCommandBuffer cmd, const Inputs& in,
                          std::source_location origin = std::source_location::current()) const
        {
            const BarrierEncoder encoder(cmd);
            constexpr auto compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            if (in.sync == ComputeSync::IndirectInstances)
            {
                // Optional compaction reads culled commands. Host reads wait for the frame fence.
                encoder.memory(compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                                   compute | VK_PIPELINE_STAGE_2_HOST_BIT,
                               VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                                   VK_ACCESS_2_HOST_READ_BIT, origin);
            }
            else if (_mode != BarrierMode::FragmentCompute || in.sync == ComputeSync::Global ||
                     (!in.output && in.sync != ComputeSync::BufferGraph))
            {
                encoder.memory(compute, VK_ACCESS_2_SHADER_WRITE_BIT, allStages,
                               VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT, origin);
            }
            else if (in.sync == ComputeSync::SampleNextMip && in.outputLevel + 1 < in.output->levels)
            {
                encoder.memory(compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, compute,
                               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, origin);
            }
            // ImageTransition and BufferGraph publish through the next explicit dependency.
        }

        template<class Step, size_t N>
        [[nodiscard]] Status graphBuffers(VkCommandBuffer cmd, const Step& step, const std::array<Buffer*, N>& slots,
                                          std::source_location origin = std::source_location::current()) const
        {
            const auto valid = [&](const auto& use)
            {
                return use.slot < N && slots[use.slot] && slots[use.slot]->handle() &&
                       use.range.fits(slots[use.slot]->size());
            };
            for (const auto& use : step.pass.buffers)
                if (!valid(use))
                    return fail(ErrorKind::InvalidState, "Missing or undersized render graph buffer");
            for (const auto& edge : step.bufferBefore)
                if (!valid(edge))
                    return fail(ErrorKind::InvalidState, "Invalid graph barrier range");

            std::array<VkBufferMemoryBarrier2, N> barriers;
            uint32_t count{};
            const auto flush = [&]()
            {
                BarrierEncoder(cmd).buffers({barriers.data(), count}, origin);
                count = 0;
            };
            for (const auto& edge : step.bufferBefore)
            {
                auto& b = barriers[count++];
                b = {VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
                b.srcStageMask = edge.src.stages;
                b.srcAccessMask = edge.src.access;
                b.dstStageMask = edge.dst.stages;
                b.dstAccessMask = edge.dst.access;
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.buffer = slots[edge.slot]->handle();
                b.offset = edge.range.offset;
                b.size = edge.range.bytes;
                if (!_batch || count == barriers.size())
                    flush();
            }
            if (count)
                flush();
            return {};
        }

        [[nodiscard]] Status graphImages(VkCommandBuffer cmd, std::span<GraphImageLayouts::Barrier> barriers,
                                         auto&& resolve, std::source_location origin = std::source_location::current())
        {
            if (barriers.empty())
                return {};
            // Resolve once. Validate the entire boundary before committing layouts or inspector snapshots.
            const auto result = prepare(barriers, resolve);
            if (result)
            {
                Texture::Batch batch(cmd, _batch, origin);
                for (size_t i = 0; i < barriers.size(); ++i)
                {
                    auto& b = barriers[i];
                    const auto& pending = _pending[i];
                    b.previous = pending.previous;
                    if (b.publishMip != VK_REMAINING_MIP_LEVELS)
                        batch.publishMip(pending.image, b.publishMip);
                    else if (b.required(b.previous))
                        batch.add(pending.image, b.layout);
                }
            }
            _pending.clear();
            return result;
        }

      private:
        struct Pending
        {
            Texture* image;
            VkImageLayout previous, next;
        };

        VkImageLayout projected(const Texture& image) const
        {
            // Ordered uses of one physical slot see prior transitions in the same boundary.
            for (auto it = _pending.rbegin(); it != _pending.rend(); ++it)
            {
                if (it->image == &image)
                    return it->next;
                if (image.aliases(*it->image))
                    return VK_IMAGE_LAYOUT_UNDEFINED;
            }
            return image.layout;
        }

        Status prepare(std::span<const GraphImageLayouts::Barrier> barriers, auto& resolve)
        {
            for (const auto& b : barriers)
            {
                auto* image = resolve(b.slot);
                if (!image || !image->handle() || b.layout == VK_IMAGE_LAYOUT_UNDEFINED)
                    return fail(ErrorKind::InvalidState, "Invalid frame graph image " + std::to_string(b.slot));
                const auto previous = projected(*image);
                if (b.preserve && previous == VK_IMAGE_LAYOUT_UNDEFINED)
                    return fail(ErrorKind::InvalidState, "Undefined frame graph image " + std::to_string(b.slot));
                if (b.publishMip != VK_REMAINING_MIP_LEVELS &&
                    (previous != VK_IMAGE_LAYOUT_GENERAL || b.layout != previous || b.publishMip + 1 >= image->levels))
                    return fail(ErrorKind::InvalidState, "Invalid frame graph mip dependency");
                _pending.push_back({image, previous, b.layout});
            }
            return {};
        }

        std::vector<Pending> _pending;
        BarrierMode _mode = BarrierMode::Synchronization2;
        bool _firstDispatch = true;
        bool _batch{};
    };
} // namespace Eugenix::Vulkan::Tutorial
