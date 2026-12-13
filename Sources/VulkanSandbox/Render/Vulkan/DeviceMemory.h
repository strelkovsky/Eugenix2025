#pragma once
#include "Result.h"
#include <string>

namespace Eugenix::Vulkan
{
    [[nodiscard]] inline Result<uint32_t> findMemoryType(
        const VkPhysicalDeviceMemoryProperties& deviceMemoryProperties, uint32_t typeFilter,
        VkMemoryPropertyFlags memoryProperties)
    {
        for (uint32_t i = 0; i < deviceMemoryProperties.memoryTypeCount; i++)
        {
            // Check if required memory type is allowed
            if ((typeFilter & (1u << i)) &&
                // Check if required properties are satisfied
                (deviceMemoryProperties.memoryTypes[i].propertyFlags & memoryProperties) == memoryProperties)
                return i;
        }

        return fail(ErrorKind::Unsupported, "No compatible memory type");
    }

    inline Result<VkDeviceMemory> allocateMemory(VkDevice device,
                                                 const VkPhysicalDeviceMemoryProperties& properties,
                                                 VkMemoryRequirements requirements,
                                                 VkMemoryPropertyFlags flags)
    {
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = requirements.size;
        EX_ASSIGN(alloc.memoryTypeIndex,
                  Vulkan::findMemoryType(properties, requirements.memoryTypeBits, flags));
        VkDeviceMemory memory{};
        EX_TRY(checkResult(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory"));
        return memory;
    }
} // namespace Eugenix::Vulkan
