#pragma once

#include <algorithm>
#include <charconv>
#include <string_view>
#include "Result.h"

namespace Eugenix::Vulkan
{
    struct GraphMemoryBudget
    {
        static constexpr VkDeviceSize MiB = 1024 * 1024;
        static constexpr VkDeviceSize imageLimit = 64 * MiB;
        static constexpr VkDeviceSize bufferLimit = 8 * MiB;

        VkDeviceSize bytes;
        bool automatic = true;

        static Result<GraphMemoryBudget> parse(std::string_view value, VkDeviceSize defaultLimit)
        {
            if (value.empty() || value == "auto")
                return GraphMemoryBudget{defaultLimit};
            if (value == "off")
                return GraphMemoryBudget{UINT64_MAX, false};

            VkDeviceSize mib{};
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, mib);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !mib || mib > UINT64_MAX / MiB)
                return fail(ErrorKind::Initialization, "Expected auto, off or a positive memory budget in MiB");
            return GraphMemoryBudget{mib * MiB, false};
        }

        const char* mode() const { return automatic ? "auto" : bytes == UINT64_MAX ? "off" : "fixed"; }

        // Exclude only the calling pool. The other pool and persistent resources
        // are already part of the driver estimate.
        VkDeviceSize limit(VkDeviceSize budget, VkDeviceSize usage, VkDeviceSize resident) const
        {
            if (!automatic || !budget)
                return bytes;
            const auto target = budget - budget / 10;
            const auto other = usage > resident ? usage - resident : 0;
            return other >= target ? 0 : std::min(bytes, target - other);
        }
    };
} // namespace Eugenix::Vulkan
