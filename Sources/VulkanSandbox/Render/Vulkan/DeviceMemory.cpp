#include "DeviceMemory.h"

namespace Eugenix::Vulkan
{
    ResourceRequirements bufferRequirements(VkDevice device, VkBuffer buffer, bool extended)
    {
        if (!extended)
        {
            ResourceRequirements result;
            vkGetBufferMemoryRequirements(device, buffer, &result.memory);
            return result;
        }

        VkBufferMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2};
        info.buffer = buffer;
        VkMemoryDedicatedRequirements flags{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
        VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &flags};
        vkGetBufferMemoryRequirements2(device, &info, &req);
        return {req.memoryRequirements, flags.requiresDedicatedAllocation != 0};
    }

    ResourceRequirements imageRequirements(VkDevice device, VkImage image, bool extended)
    {
        if (!extended)
        {
            ResourceRequirements result;
            vkGetImageMemoryRequirements(device, image, &result.memory);
            return result;
        }

        VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
        info.image = image;
        VkMemoryDedicatedRequirements flags{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
        VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &flags};
        vkGetImageMemoryRequirements2(device, &info, &req);
        return {req.memoryRequirements, flags.requiresDedicatedAllocation != 0};
    }

    Result<> DeviceAllocation::allocate(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                                        const VkMemoryRequirements& requirements, VkMemoryPropertyFlags flags,
                                        Memory::Resource resource, bool dedicated)
    {
        if (_memory || !device || !requirements.size)
            return fail(ErrorKind::InvalidState, "Invalid device memory allocation");

        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = requirements.size;
        EX_ASSIGN(alloc.memoryTypeIndex, findMemoryType(properties, requirements.memoryTypeBits, flags));

        VkMemoryAllocateFlagsInfo extra{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        if (resource.usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
        {
            extra.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
            alloc.pNext = &extra;
        }

        VkMemoryDedicatedAllocateInfo target{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        if (dedicated)
        {
            target.buffer = resource.buffer;
            target.image = resource.image;
            target.pNext = alloc.pNext;
            alloc.pNext = &target;
        }

        VkDeviceMemory memory{};
        EX_TRY(checkResult(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory"));
        _device = device;
        _memory = memory;
        _size = alloc.allocationSize;
        _type = alloc.memoryTypeIndex;
        Memory::Tracker::allocated(device, memory, properties, alloc, std::move(resource));
        return {};
    }

    bool DeviceAllocation::fits(VkDevice device, const VkMemoryRequirements& requirements, VkDeviceSize offset) const
    {
        return _memory && device == _device && (requirements.memoryTypeBits & (1u << _type)) &&
               requirements.alignment && offset % requirements.alignment == 0 &&
               offset <= _size && requirements.size <= _size - offset;
    }

    void DeviceAllocation::reset()
    {
        if (!_memory)
            return;
        Memory::Tracker::released(_device, _memory);
        vkFreeMemory(_device, _memory, nullptr);
        _memory = {};
        _device = {};
        _size = 0;
        _type = 0;
    }

    void DeviceAllocation::swap(DeviceAllocation& other) noexcept
    {
        std::swap(_device, other._device);
        std::swap(_memory, other._memory);
        std::swap(_size, other._size);
        std::swap(_type, other._type);
    }
} // namespace Eugenix::Vulkan
