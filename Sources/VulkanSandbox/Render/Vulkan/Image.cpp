#include "Image.h"

namespace Eugenix::Vulkan
{
    Result<> Image::create(VkDevice device, const VkImageCreateInfo& info, bool extended)
    {
        if (_image || !device || !info.extent.width || !info.extent.height || !info.extent.depth ||
            !info.arrayLayers || !info.mipLevels || info.format == VK_FORMAT_UNDEFINED)
            return fail(ErrorKind::Initialization, "Invalid image creation");

        VkImage image{};
        EX_TRY(checkResult(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage"));
        _device = device;
        _image = image;
        _requirements = imageRequirements(device, image, extended);
        return {};
    }

    Result<> Image::borrow(VkImage image)
    {
        if (_device || !image)
            return fail(ErrorKind::InvalidState, "Invalid borrowed image");
        _image = image;
        _bound = true;
        return {};
    }

    Result<> Image::allocate(const VkPhysicalDeviceMemoryProperties& properties,
                             const VkMemoryRequirements& requirements, Memory::Resource resource)
    {
        if (!_device || _bound)
            return fail(ErrorKind::InvalidState, "Image is not available for allocation");

        resource.image = _image;
        EX_TRY(_allocation.allocate(_device, properties, requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                    std::move(resource), _requirements.dedicated));
        auto status = bind(_allocation);
        if (!status)
            _allocation.reset();
        return status;
    }

    Result<> Image::bind(const DeviceAllocation& allocation, VkDeviceSize offset)
    {
        if (!_device || _bound || !allocation.fits(_device, _requirements.memory, offset))
            return fail(ErrorKind::InvalidState, "Invalid image memory binding");
        EX_TRY(checkResult(vkBindImageMemory(_device, _image, allocation.handle(), offset), "vkBindImageMemory"));
        _bound = true;
        return {};
    }

    void Image::reset()
    {
        if (_device)
            vkDestroyImage(_device, _image, nullptr);
        _image = {};
        _device = {};
        _requirements = {};
        _bound = false;
        _allocation.reset();
    }
} // namespace Eugenix::Vulkan
