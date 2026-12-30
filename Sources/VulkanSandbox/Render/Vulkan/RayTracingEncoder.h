#pragma once

#include "DeviceDispatch.h"
#include "ProfilingEncoder.h"

namespace Eugenix::Vulkan
{
    // Plans, storage, scratch reuse and barriers belong to the caller. Record one operation at a time.
    class RayTracingEncoder
    {
      public:
        RayTracingEncoder(VkCommandBuffer commands, const DeviceDispatch& api) : _commands(commands), _api(api) {}

        [[nodiscard]] Status build(const VkAccelerationStructureBuildGeometryInfoKHR& info,
                                   std::span<const VkAccelerationStructureBuildRangeInfoKHR> ranges) const
        {
            if (!_api.acceleration.build)
                return fail(ErrorKind::Unsupported, "Missing vkCmdBuildAccelerationStructuresKHR");
            if (!_commands || !info.dstAccelerationStructure || ranges.empty() ||
                ranges.size() != info.geometryCount || (bool(info.pGeometries) == bool(info.ppGeometries)))
                return fail(ErrorKind::InvalidState, "Invalid acceleration structure build or geometry ranges");

            const auto* data = ranges.data();
            _api.acceleration.build(_commands, 1, &info, &data);
            return {};
        }

        [[nodiscard]] Status compactSize(const GpuQueryPool& pool, VkAccelerationStructureKHR source) const
        {
            if (!_api.acceleration.writeSize)
                return fail(ErrorKind::Unsupported, "Missing vkCmdWriteAccelerationStructuresPropertiesKHR");
            return ProfilingEncoder(_commands).compactSize(pool, source, _api.acceleration.writeSize);
        }

        [[nodiscard]] Status compact(VkAccelerationStructureKHR source, VkAccelerationStructureKHR destination) const
        {
            if (!_api.acceleration.copy)
                return fail(ErrorKind::Unsupported, "Missing vkCmdCopyAccelerationStructureKHR");
            if (!_commands || !source || !destination || source == destination)
                return fail(ErrorKind::InvalidState, "Invalid acceleration structure compact copy");

            VkCopyAccelerationStructureInfoKHR info{VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR};
            info.src = source;
            info.dst = destination;
            info.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
            _api.acceleration.copy(_commands, &info);
            return {};
        }

        [[nodiscard]] Status buildMicromap(const VkMicromapBuildInfoEXT& info) const
        {
            if (!_api.micromaps.build)
                return fail(ErrorKind::Unsupported, "Missing vkCmdBuildMicromapsEXT");
            if (!_commands || !info.dstMicromap || !info.usageCountsCount ||
                (bool(info.pUsageCounts) == bool(info.ppUsageCounts)))
                return fail(ErrorKind::InvalidState, "Invalid micromap build");

            _api.micromaps.build(_commands, 1, &info);
            return {};
        }

        [[nodiscard]] Status buildClusters(const VkClusterAccelerationStructureCommandsInfoNV& info) const
        {
            if (!_api.clusters.build)
                return fail(ErrorKind::Unsupported, "Missing vkCmdBuildClusterAccelerationStructureIndirectNV");
            if (!_commands || !info.input.maxAccelerationStructureCount || !info.srcInfosArray.deviceAddress)
                return fail(ErrorKind::InvalidState, "Invalid cluster acceleration structure operation");

            _api.clusters.build(_commands, &info);
            return {};
        }

      private:
        VkCommandBuffer _commands{};
        const DeviceDispatch& _api;
    };
}
