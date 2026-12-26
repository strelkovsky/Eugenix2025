#pragma once

#include "GraphMemoryBudget.h"

namespace Eugenix::Vulkan
{
    // One driver sample and one soft limit for all automatically managed pools.
    // The pools own their resources and expose only fence-safe eviction candidates.
    struct GraphMemoryManager
    {
        static constexpr auto defaultLimit = GraphMemoryBudget::imageLimit + GraphMemoryBudget::bufferLimit;
        enum class Pool { None, Images, Buffers };

        struct Usage
        {
            VkDeviceSize images{}, buffers{};
            VkDeviceSize total() const { return images + buffers; }
            bool operator==(const Usage&) const = default;
        };

        struct Stats
        {
            Usage resident, active;
            VkDeviceSize limit{}, freed{};
            size_t evictions{};
            bool operator==(const Stats&) const = default;
        };

        GraphMemoryBudget graph{defaultLimit};
        GraphMemoryBudget images{GraphMemoryBudget::imageLimit};
        GraphMemoryBudget buffers{GraphMemoryBudget::bufferLimit};
        VkDeviceSize limit = defaultLimit;
        Usage local{UINT64_MAX, UINT64_MAX};

        void sample(VkDeviceSize budget, VkDeviceSize usage, Usage resident)
        {
            // Freeze the driver estimate until the next sample. Later cache growth
            // must not increase the allowance against a stale usage reading.
            limit = graph.limit(budget, usage, resident.total());
            if (limit == UINT64_MAX)
            {
                // Opt out of sharing and restore independent pool policies.
                local = {images.limit(budget, usage, resident.images), buffers.limit(budget, usage, resident.buffers)};
            }
            else
                local = {images.automatic ? UINT64_MAX : images.bytes, buffers.automatic ? UINT64_MAX : buffers.bytes};
        }

        // Each ceiling includes the same borrowable space. Never add the two.
        Usage ceilings(Usage active) const
        {
            if (limit == UINT64_MAX)
                return local;
            return {images.automatic ? limit - std::min(limit, active.buffers) : local.images,
                    buffers.automatic ? limit - std::min(limit, active.images) : local.buffers};
        }

        bool pressure(Usage resident) const
        {
            return resident.images > local.images || resident.buffers > local.buffers || resident.total() > limit;
        }

        // Ages are submission numbers on one queue. UINT64_MAX means protected
        // or empty. Reconsider after each whole allocation to avoid over-trimming.
        Pool next(Usage resident, uint64_t image, uint64_t buffer) const
        {
            const bool trimImages = image != UINT64_MAX && resident.images > local.images;
            const bool trimBuffers = buffer != UINT64_MAX && resident.buffers > local.buffers;
            if (trimImages || trimBuffers)
                return trimImages && (!trimBuffers || image <= buffer) ? Pool::Images : Pool::Buffers;
            if (resident.total() <= limit)
                return Pool::None;
            if (!images.automatic)
                image = UINT64_MAX;
            if (!buffers.automatic)
                buffer = UINT64_MAX;
            if (image == UINT64_MAX && buffer == UINT64_MAX)
                return Pool::None;
            return image <= buffer ? Pool::Images : Pool::Buffers;
        }
    };
} // namespace Eugenix::Vulkan
