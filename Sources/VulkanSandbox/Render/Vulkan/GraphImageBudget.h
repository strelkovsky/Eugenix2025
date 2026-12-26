#pragma once

#include <algorithm>
#include <charconv>
#include <span>
#include <string_view>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // One graphics queue. Frame slots are reused, but submission numbers never
    // restart with a camera tour or an effect change.
    struct GraphImageBudget
    {
        static constexpr VkDeviceSize MiB = 1024 * 1024;
        static constexpr VkDeviceSize defaultLimit = 64 * MiB;

        struct Policy
        {
            VkDeviceSize bytes = defaultLimit;
            bool automatic = true;

            static Result<Policy> parse(std::string_view value)
            {
                if (value.empty() || value == "auto")
                    return Policy{};
                if (value == "off")
                    return Policy{UINT64_MAX, false};

                VkDeviceSize mib{};
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, mib);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !mib || mib > UINT64_MAX / MiB)
                    return fail(ErrorKind::Initialization, "Expected auto, off or a positive image budget in MiB");
                return Policy{mib * MiB, false};
            }

            // Estimate headroom at the time of the driver sample. Exclude our own
            // heaps once, so evictions cannot repeatedly spend the same pressure.
            VkDeviceSize limit(VkDeviceSize budget, VkDeviceSize usage, VkDeviceSize resident) const
            {
                if (!automatic || !budget)
                    return bytes;
                const auto target = budget - budget / 10;
                const auto other = usage > resident ? usage - resident : 0;
                return other >= target ? 0 : std::min(bytes, target - other);
            }
        };

        struct Entry
        {
            size_t heap;
            VkDeviceSize bytes;
            uint64_t lastUse;
        };

        uint64_t issued{}, completed{};
        std::vector<uint64_t> submissions;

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
