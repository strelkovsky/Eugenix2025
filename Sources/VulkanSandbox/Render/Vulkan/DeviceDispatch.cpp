#include "DeviceDispatch.h"

#include <algorithm>

namespace Eugenix::Vulkan
{
    DeviceDispatch DeviceDispatch::load(VkDevice device, std::span<const std::string_view> enabled,
                                        PFN_vkGetDeviceProcAddr resolve)
    {
        DeviceDispatch api{};
        if (!device || !resolve)
            return api;

        const auto has = [&](std::string_view name)
        {
            return std::ranges::find(enabled, name) != enabled.end();
        };
        const auto load = [&]<class Function>(Function& function, const char* name)
        {
            function = reinterpret_cast<Function>(resolve(device, name));
        };

        if (has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME))
        {
            auto& as = api.acceleration;
            load(as.create, "vkCreateAccelerationStructureKHR");
            load(as.destroy, "vkDestroyAccelerationStructureKHR");
            load(as.getSizes, "vkGetAccelerationStructureBuildSizesKHR");
            load(as.getAddress, "vkGetAccelerationStructureDeviceAddressKHR");
            load(as.build, "vkCmdBuildAccelerationStructuresKHR");
            load(as.writeSize, "vkCmdWriteAccelerationStructuresPropertiesKHR");
            load(as.copy, "vkCmdCopyAccelerationStructureKHR");
        }
        if (has(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME))
        {
            load(api.micromaps.create, "vkCreateMicromapEXT");
            load(api.micromaps.destroy, "vkDestroyMicromapEXT");
            load(api.micromaps.getSizes, "vkGetMicromapBuildSizesEXT");
            load(api.micromaps.build, "vkCmdBuildMicromapsEXT");
        }
        if (has(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME))
        {
            load(api.clusters.getSizes, "vkGetClusterAccelerationStructureBuildSizesNV");
            load(api.clusters.build, "vkCmdBuildClusterAccelerationStructureIndirectNV");
        }
        if (has(VK_EXT_MESH_SHADER_EXTENSION_NAME))
            load(api.drawMeshTasksIndirect, "vkCmdDrawMeshTasksIndirectEXT");
        if (has(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME))
        {
            load(api.heaps.writeResources, "vkWriteResourceDescriptorsEXT");
            load(api.heaps.writeSamplers, "vkWriteSamplerDescriptorsEXT");
            load(api.heaps.bindSamplers, "vkCmdBindSamplerHeapEXT");
            load(api.heaps.bindResources, "vkCmdBindResourceHeapEXT");
            load(api.heaps.pushData, "vkCmdPushDataEXT");
        }
        if (has(VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
            load(api.diagnostics.query, "vkGetDeviceFaultInfoEXT");
        if (has(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME))
        {
            auto& diagnostics = api.diagnostics;
            load(diagnostics.mark, "vkCmdSetCheckpointNV");
            load(diagnostics.checkpoints, "vkGetQueueCheckpointDataNV");
            if (!diagnostics.mark || !diagnostics.checkpoints)
            {
                diagnostics.mark = nullptr;
                diagnostics.checkpoints = nullptr;
            }
        }
        return api;
    }
}
