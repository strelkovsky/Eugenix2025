#pragma once

#include <vulkan/vulkan.h>
#include <source_location>
#include <vector>

namespace Eugenix::Vulkan
{
    // Optional side channel for commands between draws. Only the recording thread and command
    // buffer inside Scope participate. Handles are resolved before the sample rotates its buffers.
    class ResourceEvents
    {
      public:
        enum class Op { Barrier, Global, CopyRead, CopyWrite, Upload, Update, Fill, BlitRead, BlitWrite,
                        Load, Clear, Resolve, BufferBarrier };
        static constexpr size_t limit = 32768;
        static constexpr unsigned maxColors = 8;
        static constexpr unsigned depthSlot = maxColors;
        struct BarrierStats
        {
            unsigned calls{}, batches{}, saved{}, largest{};
        };
        struct Event
        {
            Op op{};
            size_t afterPass{}; // Insert standalone transfers even when the previous pass had no draws.
            size_t before{}, pass{}; // Number of preceding draws/dispatches and 1-based pass (0 outside).
            VkImage image{};
            VkBuffer buffer{};
            VkDeviceSize offset{}, bytes{};
            unsigned mip{}, levels{1}, layer{}, layers{1};
            VkImageLayout from{}, to{};
            VkPipelineStageFlags2 srcStage{}, dstStage{};
            VkAccessFlags2 srcAccess{}, dstAccess{};
            std::source_location origin{};
            bool swapchain{}, depth{};
            unsigned call{}, batchIndex{}, batchSize{}; // 1-based, zero for legacy commands.
        };
        std::vector<Event> events;
        BarrierStats barriers;
        size_t omitted{};

        class Scope
        {
          public:
            Scope(ResourceEvents* log, VkCommandBuffer cmd) : previous(current)
            {
                current = log;
                if (log)
                {
                    log->events.clear();
                    log->barriers = {};
                    log->omitted = log->before = log->pass = log->completed = 0;
                    log->command = cmd;
                    log->resetAttachments();
                }
            }
            ~Scope() { current = previous; }
            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;
          private:
            ResourceEvents* previous;
        };

        static void attachment(VkCommandBuffer cmd, unsigned slot, VkImage image, bool load,
                               unsigned layer, unsigned layers, VkImage resolve = {})
        {
            if (!current || current->command != cmd || slot > depthSlot)
                return;
            current->attachments[slot] = {image, layer, layers};
            if (resolve)
                current->resolve = resolve;
            add(cmd, {.op = load ? Op::Load : Op::Clear, .image = image, .layer = layer, .layers = layers, .depth = slot == depthSlot});
        }

        static void clear(VkCommandBuffer cmd, unsigned slot)
        {
            if (!current || slot > depthSlot)
                return;
            const auto& target = current->attachments[slot];
            if (target.image)
                add(cmd, {.op = Op::Clear, .image = target.image, .layer = target.layer, .layers = target.layers,
                          .depth = slot == depthSlot});
        }

        static void endRendering(VkCommandBuffer cmd)
        {
            if (!current || current->command != cmd)
                return;
            if (current->resolve)
                add(cmd, {.op = Op::Resolve, .image = current->resolve});
            current->resetAttachments();
        }

        static void inPass(size_t number)
        {
            if (current)
            {
                if (!number && current->pass)
                    current->completed = current->pass;
                current->pass = number;
                current->resetAttachments();
            }
        }

        static void commands(size_t count)
        {
            if (current)
                current->before = count;
        }

        static void add(VkCommandBuffer cmd, Event e)
        {
            if (!current || current->command != cmd)
                return;
            if (current->events.size() == limit)
            {
                ++current->omitted;
                return;
            }
            e.before = current->before;
            e.afterPass = current->completed;
            e.pass = current->pass;
            current->events.push_back(e);
        }

        static void barrier(VkCommandBuffer cmd, const auto& b, VkPipelineStageFlags2 src, VkPipelineStageFlags2 dst,
                            std::source_location origin = std::source_location::current(), bool swapchain = false,
                            unsigned call = 0, unsigned index = 0, unsigned count = 0)
        {
            const auto& range = b.subresourceRange;
            add(cmd, {.op = Op::Barrier, .image = b.image, .mip = range.baseMipLevel, .levels = range.levelCount,
                      .layer = range.baseArrayLayer, .layers = range.layerCount, .from = b.oldLayout, .to = b.newLayout,
                      .srcStage = src, .dstStage = dst, .srcAccess = b.srcAccessMask, .dstAccess = b.dstAccessMask,
                      .origin = origin, .swapchain = swapchain, .call = call, .batchIndex = index, .batchSize = count});
        }

        // Record the actual call before catalog filtering, keeping one history event per dependency.
        static void barriers2(VkCommandBuffer cmd, const VkDependencyInfo& info,
                              std::source_location origin = std::source_location::current(), bool swapchain = false)
        {
            if (!current || current->command != cmd)
                return;
            auto& stats = current->barriers;
            const auto call = ++stats.calls;
            const auto count = info.imageMemoryBarrierCount + info.memoryBarrierCount + info.bufferMemoryBarrierCount;
            if (count > 1)
            {
                ++stats.batches;
                stats.saved += count - 1;
                if (stats.largest < count)
                    stats.largest = count;
            }
            unsigned index = 0;
            for (unsigned i = 0; i < info.memoryBarrierCount; ++i)
            {
                const auto& b = info.pMemoryBarriers[i];
                add(cmd, {.op = Op::Global, .srcStage = b.srcStageMask, .dstStage = b.dstStageMask,
                          .srcAccess = b.srcAccessMask, .dstAccess = b.dstAccessMask, .origin = origin,
                          .call = call, .batchIndex = ++index, .batchSize = count});
            }
            for (unsigned i = 0; i < info.bufferMemoryBarrierCount; ++i)
            {
                const auto& b = info.pBufferMemoryBarriers[i];
                add(cmd, {.op = Op::BufferBarrier, .buffer = b.buffer, .offset = b.offset, .bytes = b.size,
                          .srcStage = b.srcStageMask, .dstStage = b.dstStageMask,
                          .srcAccess = b.srcAccessMask, .dstAccess = b.dstAccessMask, .origin = origin,
                          .call = call, .batchIndex = ++index, .batchSize = count});
            }
            for (unsigned i = 0; i < info.imageMemoryBarrierCount; ++i)
            {
                const auto& b = info.pImageMemoryBarriers[i];
                barrier(cmd, b, b.srcStageMask, b.dstStageMask, origin, swapchain, call, ++index, count);
            }
        }

        static void copy(VkCommandBuffer cmd, VkBuffer src, VkBuffer dst, VkBufferCopy region)
        {
            add(cmd, {.op = Op::CopyRead, .buffer = src, .offset = region.srcOffset, .bytes = region.size});
            add(cmd, {.op = Op::CopyWrite, .buffer = dst, .offset = region.dstOffset, .bytes = region.size});
        }

      private:
        inline static thread_local ResourceEvents* current{};
        struct Attachment
        {
            VkImage image{};
            unsigned layer{}, layers{};
        };

        void resetAttachments()
        {
            resolve = {};
            for (auto& target : attachments)
                target = {};
        }

        Attachment attachments[depthSlot + 1]{};
        VkImage resolve{};
        VkCommandBuffer command{};
        size_t before{}, pass{}, completed{};
    };
} // namespace Eugenix::Vulkan
