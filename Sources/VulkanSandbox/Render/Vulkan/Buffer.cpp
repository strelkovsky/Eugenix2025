#include "Buffer.h"

namespace Eugenix::Vulkan
{
    Buffer::~Buffer()
    {
        if (data)
            vkUnmapMemory(device, _allocation.handle());
        if (buffer)
            vkDestroyBuffer(device, buffer, nullptr);
        // _allocation is released after the buffer. A shared block stays with the pool.
    }

    Result<ResourceRequirements> Buffer::create(VkDevice device, size_t bytes, VkBufferUsageFlags usage,
                                                bool extended)
    {
        if (buffer || !device || !bytes || !usage)
            return fail(ErrorKind::Initialization, "Invalid buffer initialization");

        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT; // Inspector snapshots.
        VkBuffer handle{};
        EX_TRY(checkResult(vkCreateBuffer(device, &info, nullptr, &handle), "vkCreateBuffer"));
        this->device = device;
        this->bytes = bytes;
        buffer = handle;
        _usage = usage;
        const auto requirements = bufferRequirements(device, buffer, extended);
        _bindingBytes = requirements.memory.size;
        return requirements;
    }

    Result<> Buffer::bind(const DeviceAllocation& allocation, const VkMemoryRequirements& requirements,
                          VkDeviceSize offset)
    {
        if (!buffer || !allocation.fits(device, requirements, offset))
            return fail(ErrorKind::InvalidState, "Invalid buffer memory binding");
        return checkResult(vkBindBufferMemory(device, buffer, allocation.handle(), offset), "vkBindBufferMemory");
    }

    Result<> Buffer::initialize(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                                size_t bytes, VkBufferUsageFlags usage, const void* initial,
                                BufferMemory placement, std::source_location origin, bool extended)
    {
        if (buffer || (initial && placement == BufferMemory::DeviceLocal))
            return fail(ErrorKind::Initialization, "Invalid buffer initialization");

        // Publish only a fully bound buffer. Any failure releases the candidate immediately.
        Buffer candidate;
        ResourceRequirements requirements;
        EX_ASSIGN(requirements, candidate.create(device, bytes, usage, extended));
        VkMemoryPropertyFlags flags{};
        if (placement != BufferMemory::HostCoherent)
            flags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        if (placement != BufferMemory::DeviceLocal)
            flags |= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        Memory::Resource resource{.kind = Memory::classify(usage), .buffer = candidate.buffer,
                                  .usage = usage, .origin = origin};
        EX_TRY(candidate._allocation.allocate(device, properties, requirements.memory, flags,
                                              std::move(resource), requirements.dedicated));
        EX_TRY(candidate.bind(candidate._allocation, requirements.memory, 0));
        if (placement != BufferMemory::DeviceLocal)
        {
            void* mapped{};
            EX_TRY(checkResult(vkMapMemory(device, candidate._allocation.handle(), 0, bytes, 0, &mapped), "vkMapMemory"));
            candidate.data = mapped;
            if (initial)
                EX_TRY(candidate.write(initial, bytes));
        }
        swap(candidate);
        return {};
    }
} // namespace Eugenix::Vulkan
