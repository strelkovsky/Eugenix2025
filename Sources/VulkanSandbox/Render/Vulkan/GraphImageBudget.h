#pragma once

#include <algorithm>
#include <span>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // One graphics queue. Frame slots are reused, but submission numbers never
    // restart with a camera tour or an effect change.
    struct GraphImageBudget
    {
        struct Entry
        {
            size_t heap;
            VkDeviceSize bytes;
            uint64_t lastUse;
        };

        uint64_t issued{}, completed{};
        std::vector<uint64_t> submissions;

        // Recreating targets drains the queue, but cached buffers may survive.
        // Preserve the clock so their ages remain comparable to new image heaps.
        void drain()
        {
            completed = issued;
            submissions.clear();
        }

        uint64_t record(size_t slot)
        {
            if (slot >= submissions.size())
                submissions.resize(slot + 1);
            return submissions[slot] = ++issued;
        }

        // Called only after the slot fence. All earlier submissions on the same
        // queue have completed too. A drained resize may have cleared the slots.
        void complete(size_t slot)
        {
            if (slot < submissions.size())
            {
                completed = std::max(completed, submissions[slot]);
                submissions[slot] = 0;
            }
        }

        // Whole heaps only. The latest plan stays bound even if its fence has
        // signaled: an unchanged graph will use those exact bindings again.
        std::vector<Entry> victims(std::span<const Entry> heaps, VkDeviceSize excess) const
        {
            std::vector<Entry> idle;
            for (const auto& entry : heaps)
                if (entry.bytes && entry.lastUse < issued && entry.lastUse <= completed)
                    idle.push_back(entry);

            std::stable_sort(idle.begin(), idle.end(), [](const Entry& a, const Entry& b)
            {
                return a.lastUse < b.lastUse;
            });
            size_t count = 0;
            while (count < idle.size() && excess)
                excess -= std::min(excess, idle[count++].bytes);
            idle.resize(count);
            return idle;
        }
    };
} // namespace Eugenix::Vulkan
