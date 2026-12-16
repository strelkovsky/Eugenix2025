#pragma once

#include "ShadowAlpha.h"
#include <vulkan/vulkan_core.h>
#include <optional>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct ClusterGeometry;

    enum class BuildPreference
    {
        Trace,
        Driver,
        Build
    };

    constexpr const char* preferenceName(BuildPreference preference)
    {
        switch (preference)
        {
        case BuildPreference::Trace:
            return "trace";
        case BuildPreference::Build:
            return "build";
        default:
            return "default";
        }
    }

    constexpr std::optional<BuildPreference> buildPreference(std::string_view value)
    {
        if (value.empty())
            return BuildPreference::Trace;
        for (auto mode : {BuildPreference::Trace, BuildPreference::Driver, BuildPreference::Build})
            if (value == preferenceName(mode))
                return mode;
        return std::nullopt;
    }

    struct RayBuildOptions
    {
        BuildPreference preference = BuildPreference::Trace;
        ShadowAlpha alpha{};
        bool opacity{}, compactBlas{};
        const ClusterGeometry* clusters{};
        bool packClusters{};

        // Use the same hint for size queries and recording. Compaction is a separate
        // capability of triangle BLAS and requires a working compact-size query.
        constexpr VkBuildAccelerationStructureFlagsKHR bottomFlags(bool sizeQuery) const
        {
            VkBuildAccelerationStructureFlagsKHR flags = 0;
            if (preference == BuildPreference::Trace)
                flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
            if (preference == BuildPreference::Build)
                flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
            if (!clusters && compactBlas && sizeQuery)
                flags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
            return flags;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
