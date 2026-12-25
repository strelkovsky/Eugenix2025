#pragma once

#include <algorithm>
#include <map>
#include <span>
#include "RenderGraphRanges.h"

namespace Eugenix::Vulkan
{
    // One contiguous VkBuffer per logical slot. The compiler splits its uses at
    // byte boundaries, but a placement always moves the entire buffer as a unit.
    struct GraphTransientBuffer
    {
        struct Segment
        {
            GraphBufferRange range;
            size_t first, last;
            VkPipelineStageFlags2 stages{};
            VkAccessFlags2 access{};
            bool operator==(const Segment&) const = default;
        };

        size_t slot;
        VkDeviceSize bytes;
        VkBufferUsageFlags usage;
        std::vector<Segment> segments;
        bool operator==(const GraphTransientBuffer&) const = default;
    };

    struct GraphBufferAllocation
    {
        std::vector<VkDeviceSize> offsets;
        std::map<size_t, VkMemoryBarrier2> handoffs;
        VkDeviceSize bytes{}, separate{};

        static Result<GraphBufferAllocation> pack(std::span<const GraphTransientBuffer> buffers,
                                                  std::span<const VkMemoryRequirements> requirements, bool reuse)
        {
            if (buffers.size() != requirements.size())
                return fail(ErrorKind::Initialization, "Incomplete transient buffer requirements");

            GraphBufferAllocation result;
            for (size_t i = 0; i < buffers.size(); ++i)
            {
                const auto& req = requirements[i];
                const auto& buffer = buffers[i];
                if (!req.alignment || !buffer.bytes || req.size < buffer.bytes || buffer.segments.empty() ||
                    req.size > UINT64_MAX - result.separate)
                    return fail(ErrorKind::Initialization, "Invalid transient buffer requirements");
                result.separate += req.size;
                for (const auto& segment : buffer.segments)
                    if (!segment.range.fits(buffer.bytes) || segment.first > segment.last)
                        return fail(ErrorKind::Initialization, "Invalid transient buffer lifetime");

                VkDeviceSize offset = reuse ? 0 : result.bytes;
                for (;;)
                {
                    const auto padding = (req.alignment - offset % req.alignment) % req.alignment;
                    if (padding > UINT64_MAX - offset || req.size > UINT64_MAX - offset - padding)
                        return fail(ErrorKind::Initialization, "Transient buffer block overflow");
                    offset += padding;
                    VkDeviceSize next = offset;
                    for (size_t j = 0; j < i; ++j)
                    {
                        const auto base = result.offsets[j];
                        if (offset >= base + requirements[j].size || base >= offset + req.size)
                            continue;
                        for (const auto& a : buffers[j].segments)
                            for (const auto& b : buffer.segments)
                            {
                                if (a.last < b.first || b.last < a.first)
                                    continue;
                                const auto end = base + a.range.end(buffers[j].bytes);
                                if (offset + b.range.offset < end && base + a.range.offset < offset + b.range.end(buffer.bytes))
                                    next = std::max(next, end - b.range.offset);
                            }
                    }
                    if (next == offset)
                        break;
                    offset = next;
                }
                result.offsets.push_back(offset);
                result.bytes = std::max(result.bytes, offset + req.size);

                // Different VkBuffer handles can refer to the same bytes. An ordinary
                // buffer barrier only scopes one handle, so publish across aliases here.
                for (size_t j = 0; j < i; ++j)
                {
                    const auto base = result.offsets[j];
                    for (const auto& a : buffers[j].segments)
                        for (const auto& b : buffer.segments)
                        {
                            if (offset + b.range.offset >= base + a.range.end(buffers[j].bytes) ||
                                base + a.range.offset >= offset + b.range.end(buffer.bytes))
                                continue;
                            const auto& src = a.last < b.first ? a : b;
                            const auto& dst = a.last < b.first ? b : a;
                            auto& barrier = result.handoffs[dst.first];
                            barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
                            barrier.srcStageMask |= src.stages;
                            barrier.srcAccessMask |= src.access;
                            barrier.dstStageMask |= dst.stages;
                            barrier.dstAccessMask |= dst.access;
                        }
                }
            }
            return result;
        }
    };
} // namespace Eugenix::Vulkan
