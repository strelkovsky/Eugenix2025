#include "Render/Vulkan/RayTracingEncoder.h"

#include <array>
#include <cstdio>

using namespace Eugenix::Vulkan;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Ray tracing encoder check failed at line %d: %s\n", __LINE__, #expression); \
            return 1; \
        } \
    } while (false)

namespace
{
    const auto device = reinterpret_cast<VkDevice>(1);
    const auto commands = reinterpret_cast<VkCommandBuffer>(2);
    const auto bottom = reinterpret_cast<VkAccelerationStructureKHR>(3);
    const auto packed = reinterpret_cast<VkAccelerationStructureKHR>(4);
    const auto micromap = reinterpret_cast<VkMicromapEXT>(5);
    std::string_view missing;
    unsigned requests{}, builds{}, copies{}, maps{}, clusters{};
    bool valid = true;

    VKAPI_ATTR void VKAPI_CALL build(VkCommandBuffer cmd, uint32_t count,
                                     const VkAccelerationStructureBuildGeometryInfoKHR* info,
                                     const VkAccelerationStructureBuildRangeInfoKHR* const* ranges)
    {
        valid &= cmd == commands && count == 1 && info->dstAccelerationStructure == bottom &&
                 info->geometryCount == 2 && (*ranges)[0].primitiveCount == 7 && (*ranges)[1].primitiveCount == 9;
        ++builds;
    }

    VKAPI_ATTR void VKAPI_CALL copy(VkCommandBuffer cmd, const VkCopyAccelerationStructureInfoKHR* info)
    {
        valid &= cmd == commands && info->sType == VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR &&
                 info->mode == VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR &&
                 info->src == bottom && info->dst == packed;
        ++copies;
    }

    VKAPI_ATTR void VKAPI_CALL buildMap(VkCommandBuffer cmd, uint32_t count, const VkMicromapBuildInfoEXT* info)
    {
        valid &= cmd == commands && count == 1 && info->dstMicromap == micromap;
        ++maps;
    }

    VKAPI_ATTR void VKAPI_CALL buildClusters(VkCommandBuffer cmd, const VkClusterAccelerationStructureCommandsInfoNV* info)
    {
        valid &= cmd == commands && info->srcInfosArray.deviceAddress == 64 &&
                 info->input.maxAccelerationStructureCount == 10;
        ++clusters;
    }

    VKAPI_ATTR void VKAPI_CALL unused() { valid = false; }

    VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL resolve(VkDevice owner, const char* entry)
    {
        ++requests;
        valid &= owner == device;
        const std::string_view name(entry);
        if (name == missing)
            return nullptr;
        if (name == "vkCmdBuildAccelerationStructuresKHR")
            return reinterpret_cast<PFN_vkVoidFunction>(build);
        if (name == "vkCmdCopyAccelerationStructureKHR")
            return reinterpret_cast<PFN_vkVoidFunction>(copy);
        if (name == "vkCmdBuildMicromapsEXT")
            return reinterpret_cast<PFN_vkVoidFunction>(buildMap);
        if (name == "vkCmdBuildClusterAccelerationStructureIndirectNV")
            return reinterpret_cast<PFN_vkVoidFunction>(buildClusters);
        return unused; // Other entry points are checked for presence only.
    }
}

int main()
{
    constexpr std::string_view extensions[] = {
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME,
        VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_EXT_MESH_SHADER_EXTENSION_NAME,
        VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME, VK_EXT_DEVICE_FAULT_EXTENSION_NAME,
        VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME
    };

    const auto disabled = DeviceDispatch::load(device, {}, resolve);
    CHECK(!disabled.acceleration && !disabled.micromaps && !disabled.clusters && !disabled.heaps);
    CHECK(!disabled.drawMeshTasksIndirect && !disabled.diagnostics.query && !requests);
    const auto onlyAS = std::span(extensions).first(1);
    missing = "vkCmdCopyAccelerationStructureKHR";
    const auto basic = DeviceDispatch::load(device, onlyAS, resolve);
    CHECK(basic.acceleration && !basic.acceleration.canCompact() && !basic.micromaps && requests == 7);
    CHECK(!RayTracingEncoder(commands, basic).compact(bottom, packed));
    missing = "vkCmdBuildAccelerationStructuresKHR";
    CHECK(!DeviceDispatch::load(device, onlyAS, resolve).acceleration);
    missing = "vkCmdBuildMicromapsEXT";
    CHECK(!DeviceDispatch::load(device, extensions, resolve).micromaps);
    missing = "vkGetClusterAccelerationStructureBuildSizesNV";
    CHECK(!DeviceDispatch::load(device, extensions, resolve).clusters);
    missing = "vkCmdPushDataEXT";
    CHECK(!DeviceDispatch::load(device, extensions, resolve).heaps);
    missing = "vkGetQueueCheckpointDataNV";
    const auto partial = DeviceDispatch::load(device, extensions, resolve);
    CHECK(partial.diagnostics.query && !partial.diagnostics.mark && !partial.diagnostics.checkpoints);

    missing = {};
    requests = 0;
    const auto api = DeviceDispatch::load(device, extensions, resolve);
    CHECK(api.acceleration && api.acceleration.canCompact() && api.micromaps && api.clusters);
    CHECK(api.heaps && api.drawMeshTasksIndirect && api.diagnostics.query && api.diagnostics.mark &&
          api.diagnostics.checkpoints && requests == 22);
    const RayTracingEncoder encoder(commands, api);
    const RayTracingEncoder unavailable(commands, disabled);
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    const std::array<VkAccelerationStructureGeometryKHR, 2> geometry{};
    const VkAccelerationStructureBuildRangeInfoKHR ranges[] = {{7}, {9}};
    info.geometryCount = uint32_t(geometry.size());
    info.pGeometries = geometry.data();
    CHECK(!encoder.build(info, ranges));
    info.dstAccelerationStructure = bottom;
    CHECK(!unavailable.build(info, ranges));
    CHECK(!RayTracingEncoder(VK_NULL_HANDLE, api).build(info, ranges));
    CHECK(!encoder.build(info, std::span(ranges).first(1)));
    CHECK(encoder.build(info, ranges) && builds == 1);
    CHECK(!encoder.compact(bottom, bottom) && !encoder.compact(bottom, VK_NULL_HANDLE));
    CHECK(encoder.compact(bottom, packed) && copies == 1);

    VkMicromapBuildInfoEXT map{VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT};
    map.dstMicromap = micromap;
    CHECK(!encoder.buildMicromap(map));
    const VkMicromapUsageEXT usage{16, 2, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT};
    map.usageCountsCount = 1;
    map.pUsageCounts = &usage;
    CHECK(!unavailable.buildMicromap(map));
    CHECK(encoder.buildMicromap(map) && maps == 1);

    VkClusterAccelerationStructureCommandsInfoNV op{VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV};
    op.input.maxAccelerationStructureCount = 10;
    CHECK(!encoder.buildClusters(op));
    op.srcInfosArray.deviceAddress = 64;
    CHECK(!unavailable.buildClusters(op));
    CHECK(encoder.buildClusters(op) && clusters == 1);
    CHECK(valid && requests == 22);
    return 0;
}
