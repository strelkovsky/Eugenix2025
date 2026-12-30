#pragma once

#include "DeviceMemory.h"

namespace Eugenix::Vulkan
{
    // An image can own its storage, borrow a pool allocation or wrap a swapchain handle.
    // Views and image layout tracking belong to Texture.
    class Image
    {
      public:
        Image() = default;
        Image(const Image&) = delete;
        Image& operator=(const Image&) = delete;
        ~Image() { reset(); }

        Result<> create(VkDevice device, const VkImageCreateInfo& info, bool extended);
        Result<> borrow(VkImage image);
        Result<> allocate(const VkPhysicalDeviceMemoryProperties& properties,
                          const VkMemoryRequirements& requirements, Memory::Resource resource);
        Result<> bind(const DeviceAllocation& allocation, VkDeviceSize offset = 0);
        void reset();

        VkImage handle() const { return _image; }
        VkDevice device() const { return _device; }
        const ResourceRequirements& requirements() const { return _requirements; }
        const DeviceAllocation& allocation() const { return _allocation; }

      private:
        VkDevice _device{};
        VkImage _image{};
        ResourceRequirements _requirements{};
        DeviceAllocation _allocation;
        bool _bound{};
    };
} // namespace Eugenix::Vulkan
