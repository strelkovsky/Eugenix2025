#pragma once
#include "Render/Vulkan/Resources.h"
#include <stdexcept>
#include <string>

namespace Eugenix::Vulkan::Tutorial
{
    constexpr auto hdr = VK_FORMAT_R16G16B16A16_SFLOAT;
    constexpr auto depthFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
    constexpr auto depthBits = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    constexpr auto allStages = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    inline void check(VkResult result)
    {
        if (result != VK_SUCCESS)
            throw std::runtime_error("Vulkan error " + std::to_string(result));
    }

    inline VkDeviceMemory allocateMemory(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                                         VkMemoryRequirements requirements, VkMemoryPropertyFlags flags)
    {
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = requirements.size;
        alloc.memoryTypeIndex = Vulkan::findMemoryType(properties, requirements.memoryTypeBits, flags);
        VkDeviceMemory memory{};
        check(vkAllocateMemory(device, &alloc, nullptr, &memory));
        return memory;
    }
} // namespace Eugenix::Vulkan::Tutorial
