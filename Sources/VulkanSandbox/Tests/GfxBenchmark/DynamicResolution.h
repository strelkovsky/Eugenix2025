#pragma once

#include <array>
#include <charconv>
#include <optional>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct DynamicResolution
    {
        static constexpr std::array scales = {100u, 85u, 75u, 67u};
        static constexpr int minFps = 30, maxFps = 360;

        struct Sample
        {
            int level = -1;
            bool measured{};
        };

        bool enabled{};
        int fps = 144;
        int level{};
        double filteredMs{};
        unsigned changes{}, overBudget{}, timed{};
        std::array<unsigned, scales.size()> frames{};

        bool configure(std::string_view value)
        {
            if (value.empty() || value == "off")
            {
                enabled = false;
                return true;
            }
            int target{};
            const auto end = value.data() + value.size();
            const auto result = std::from_chars(value.data(), end, target);
            if (result.ec != std::errc{} || result.ptr != end || target < minFps || target > maxFps)
                return false;
            enabled = true;
            fps = target;
            return true;
        }

        constexpr double budget() const
        {
            return 1000.0 / fps;
        }

        constexpr void reset()
        {
            level = 0;
            changes = overBudget = timed = 0;
            frames = {};
            resetFilter();
        }

        constexpr void complete(Sample sample, std::optional<double> gpuMs)
        {
            if (sample.level < 0)
                return;
            if (sample.measured)
                ++frames[sample.level];
            if (!gpuMs || !(*gpuMs > 0.0))
                return;
            if (sample.measured)
            {
                ++timed;
                overBudget += *gpuMs > budget();
            }
            // Count every measured frame, but never steer with a previous scale's timing.
            if (sample.level != level || ++age <= 4)
                return;

            // Prime the EMA with a running mean. A slow first sample after a
            // scale change should not dominate the whole settling interval.
            const double weight = age < 12 ? 1.0 / (age - 4) : .125;
            filteredMs += (*gpuMs - filteredMs) * weight;
            const bool slow = filteredMs > budget() * 1.04;
            // Raising quality costs more pixels. Require headroom for the next step
            // to avoid bouncing between two adjacent scales at a steady workload.
            const double ratio = level ? double(scales[level - 1]) / scales[level] : 1.0;
            const bool fast = filteredMs * (.25 + .75 * ratio * ratio) < budget() * .96;
            pressure = slow ? pressure + 1 : 0;
            headroom = fast ? headroom + 1 : 0;
            if (age < 16)
                return;
            if (level + 1 < int(scales.size()) && pressure >= 5)
                ++level;
            else if (level && headroom >= 24)
                --level;
            else
                return;
            if (sample.measured)
                ++changes;
            resetFilter();
        }

      private:
        unsigned age{}, pressure{}, headroom{};

        constexpr void resetFilter()
        {
            age = pressure = headroom = 0;
            filteredMs = 0.0;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
