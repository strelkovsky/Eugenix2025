#pragma once

#include <span>
#include <string_view>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // One table per logical device. Load only extensions from the successful vkCreateDevice request.
    struct DeviceDispatch
    {
        struct Acceleration
        {
            PFN_vkCreateAccelerationStructureKHR create{};
            PFN_vkDestroyAccelerationStructureKHR destroy{};
            PFN_vkGetAccelerationStructureBuildSizesKHR getSizes{};
            PFN_vkGetAccelerationStructureDeviceAddressKHR getAddress{};
            PFN_vkCmdBuildAccelerationStructuresKHR build{};
            PFN_vkCmdWriteAccelerationStructuresPropertiesKHR writeSize{};
            PFN_vkCmdCopyAccelerationStructureKHR copy{};

            explicit operator bool() const { return create && destroy && getSizes && getAddress && build; }
            bool canCompact() const { return writeSize && copy; }
        };

        struct Micromaps
        {
            PFN_vkCreateMicromapEXT create{};
            PFN_vkDestroyMicromapEXT destroy{};
            PFN_vkGetMicromapBuildSizesEXT getSizes{};
            PFN_vkCmdBuildMicromapsEXT build{};

            explicit operator bool() const { return create && destroy && getSizes && build; }
        };

        struct Clusters
        {
            PFN_vkGetClusterAccelerationStructureBuildSizesNV getSizes{};
            PFN_vkCmdBuildClusterAccelerationStructureIndirectNV build{};

            explicit operator bool() const { return getSizes && build; }
        };

        struct Heaps
        {
            PFN_vkWriteResourceDescriptorsEXT writeResources{};
            PFN_vkWriteSamplerDescriptorsEXT writeSamplers{};
            PFN_vkCmdBindSamplerHeapEXT bindSamplers{};
            PFN_vkCmdBindResourceHeapEXT bindResources{};
            PFN_vkCmdPushDataEXT pushData{};

            explicit operator bool() const
            {
                return writeResources && writeSamplers && bindSamplers && bindResources && pushData;
            }
        };

        struct Diagnostics
        {
            PFN_vkGetDeviceFaultInfoEXT query{};
            PFN_vkCmdSetCheckpointNV mark{};
            PFN_vkGetQueueCheckpointDataNV checkpoints{};
        };

        Acceleration acceleration;
        Micromaps micromaps;
        Clusters clusters;
        Heaps heaps;
        Diagnostics diagnostics;
        PFN_vkCmdDrawMeshTasksIndirectEXT drawMeshTasksIndirect{};

        static DeviceDispatch load(VkDevice device, std::span<const std::string_view> enabled,
                                   PFN_vkGetDeviceProcAddr resolve = vkGetDeviceProcAddr);
    };
}
