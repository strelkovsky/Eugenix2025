#pragma once
#include "Result.h"
#include "MemoryTracker.h"
#include <string>

namespace Eugenix::Vulkan
{
    struct DeviceLocalMemory
    {
        VkDeviceSize capacity{}, usage{}, budget{};

        // Multiple memory types can refer to the same heap. Count each local heap once.
        static constexpr DeviceLocalMemory collect(const VkPhysicalDeviceMemoryProperties& properties,
                                                   const VkPhysicalDeviceMemoryBudgetPropertiesEXT* estimates)
        {
            DeviceLocalMemory stats;
            for (uint32_t i = 0; i < properties.memoryHeapCount; ++i)
            {
                const auto& heap = properties.memoryHeaps[i];
                if (!(heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT))
                    continue;

                stats.capacity += heap.size;
                if (estimates)
                {
                    stats.usage += estimates->heapUsage[i];
                    stats.budget += estimates->heapBudget[i];
                }
            }
            return stats;
        }

        static VkPhysicalDeviceMemoryBudgetPropertiesEXT estimates(VkPhysicalDevice gpu)
        {
            VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
            VkPhysicalDeviceMemoryProperties2 current{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            current.pNext = &budget;
            vkGetPhysicalDeviceMemoryProperties2(gpu, &current);
            return budget;
        }

        static DeviceLocalMemory query(VkPhysicalDevice gpu,
                                       const VkPhysicalDeviceMemoryProperties& properties, bool enabled)
        {
            if (!enabled)
                return collect(properties, nullptr);

            const auto stats = estimates(gpu);
            return collect(properties, &stats);
        }
    };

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
                                                 VkMemoryPropertyFlags flags, Memory::Resource resource,
                                                 VkMemoryAllocateFlags allocationFlags = 0, bool dedicatedAllocation = false,
                                                 uint32_t* allocatedType = nullptr)
    {
        VkMemoryAllocateFlagsInfo extra{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        extra.flags = allocationFlags;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        if (allocationFlags)
            alloc.pNext = &extra;
        VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        if (dedicatedAllocation)
        {
            dedicated.buffer = resource.buffer;
            dedicated.image = resource.image;
            dedicated.pNext = alloc.pNext;
            alloc.pNext = &dedicated;
        }
        alloc.allocationSize = requirements.size;
        EX_ASSIGN(alloc.memoryTypeIndex,
                  Vulkan::findMemoryType(properties, requirements.memoryTypeBits, flags));
        VkDeviceMemory memory{};
        EX_TRY(checkResult(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory"));
        Memory::Tracker::allocated(device, memory, properties, alloc, resource);
        if (allocatedType)
            *allocatedType = alloc.memoryTypeIndex;
        return memory;
    }

    inline void freeMemory(VkDevice device, VkDeviceMemory memory)
    {
        if (memory)
        {
            Memory::Tracker::released(device, memory);
            vkFreeMemory(device, memory, nullptr);
        }
    }
} // namespace Eugenix::Vulkan
