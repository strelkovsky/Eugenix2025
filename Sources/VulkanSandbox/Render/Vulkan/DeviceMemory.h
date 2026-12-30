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

    struct ResourceRequirements
    {
        VkMemoryRequirements memory{};
        bool dedicated{};
    };

    // The core 1.0 samples cannot use vkGet*MemoryRequirements2.
    ResourceRequirements bufferRequirements(VkDevice device, VkBuffer buffer, bool extended);
    ResourceRequirements imageRequirements(VkDevice device, VkImage image, bool extended);

    // One owner per allocation, even when many graph resources share its storage.
    class DeviceAllocation
    {
      public:
        DeviceAllocation() = default;
        DeviceAllocation(const DeviceAllocation&) = delete;
        DeviceAllocation& operator=(const DeviceAllocation&) = delete;
        ~DeviceAllocation() { reset(); }

        Result<> allocate(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                          const VkMemoryRequirements& requirements, VkMemoryPropertyFlags flags,
                          Memory::Resource resource, bool dedicated = false);
        void reset();
        void swap(DeviceAllocation& other) noexcept;

        VkDeviceMemory handle() const { return _memory; }
        VkDeviceSize size() const { return _size; }
        uint32_t type() const { return _type; }
        bool fits(VkDevice device, const VkMemoryRequirements& requirements, VkDeviceSize offset) const;

      private:
        VkDevice _device{};
        VkDeviceMemory _memory{};
        VkDeviceSize _size{};
        uint32_t _type{};
    };
} // namespace Eugenix::Vulkan
