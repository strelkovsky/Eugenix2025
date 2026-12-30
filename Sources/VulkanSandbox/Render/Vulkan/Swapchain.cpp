#include "Swapchain.h"

#include "DeviceInfo.h"
#include "Resources.h"
#include <algorithm>
#include <limits>

namespace Eugenix::Vulkan
{
    namespace
    {
        Result<VkSurfaceFormatKHR> chooseFormat(const VulkanDeviceInfo& vk)
        {
            uint32_t count{};
            const auto query = [&](VkSurfaceFormatKHR* formats) {
                return vkGetPhysicalDeviceSurfaceFormatsKHR(vk.physicalDevice, vk.surface, &count, formats);
            };
            EX_TRY(checkResult(query(nullptr), "vkGetPhysicalDeviceSurfaceFormatsKHR"));
            std::vector<VkSurfaceFormatKHR> formats(count);
            if (count)
                EX_TRY(checkResult(query(formats.data()), "vkGetPhysicalDeviceSurfaceFormatsKHR"));
            if (!count)
                return fail(ErrorKind::Unsupported, "No surface formats");
            formats.resize(count);
            for (const auto& format : formats)
                if (format.format == VK_FORMAT_B8G8R8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                    return format;
            if (formats.front().format == VK_FORMAT_UNDEFINED)
                return VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_SRGB, formats.front().colorSpace};
            return formats.front();
        }

        Result<VkPresentModeKHR> choosePresentMode(const VulkanDeviceInfo& vk)
        {
            uint32_t count{};
            const auto query = [&](VkPresentModeKHR* modes) {
                return vkGetPhysicalDeviceSurfacePresentModesKHR(vk.physicalDevice, vk.surface, &count, modes);
            };
            EX_TRY(checkResult(query(nullptr), "vkGetPhysicalDeviceSurfacePresentModesKHR"));
            std::vector<VkPresentModeKHR> modes(count);
            if (count)
                EX_TRY(checkResult(query(modes.data()), "vkGetPhysicalDeviceSurfacePresentModesKHR"));
            modes.resize(count);
            const auto preferred = vk.enabled.forcedPresentMode.value_or(VK_PRESENT_MODE_MAILBOX_KHR);
            if (std::ranges::find(modes, preferred) != modes.end())
                return preferred;
            if (vk.enabled.forcedPresentMode || modes.empty())
                return fail(ErrorKind::Unsupported, "Requested presentation mode unavailable");
            return VK_PRESENT_MODE_FIFO_KHR;
        }
    }

    Swapchain::~Swapchain()
    {
        reset();
    }

    Status Swapchain::replace(const VulkanDeviceInfo& vk, VkExtent2D framebuffer)
    {
        if (!vk.device || !vk.surface || (_device && _device != vk.device))
            return fail(ErrorKind::InvalidState, "Invalid swapchain device or surface");

        VkSurfaceCapabilitiesKHR caps{};
        EX_TRY(checkResult(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk.physicalDevice, vk.surface, &caps),
                           "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));

        if (!framebuffer.width || !framebuffer.height || !caps.currentExtent.width || !caps.currentExtent.height ||
            !caps.maxImageExtent.width || !caps.maxImageExtent.height)
            return fail(ErrorKind::Vulkan, "Surface has no drawable area", VK_ERROR_OUT_OF_DATE_KHR);

        VkSurfaceFormatKHR format{};
        VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        EX_ASSIGN(format, chooseFormat(vk));
        EX_ASSIGN(info.presentMode, choosePresentMode(vk));
        info.surface = vk.surface;
        info.minImageCount = caps.minImageCount + 1;
        if (caps.maxImageCount)
            info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
        info.imageFormat = format.format;
        info.imageColorSpace = format.colorSpace;
        info.imageExtent = caps.currentExtent;
        if (caps.currentExtent.width == std::numeric_limits<uint32_t>::max())
        {
            info.imageExtent.width = std::clamp(framebuffer.width, caps.minImageExtent.width, caps.maxImageExtent.width);
            info.imageExtent.height = std::clamp(framebuffer.height, caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        info.imageArrayLayers = 1;
        info.imageUsage = vk.enabled.forcedImageUsage.value_or(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) |
                          (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        if ((caps.supportedUsageFlags & info.imageUsage) != info.imageUsage)
            return fail(ErrorKind::Unsupported, "Unsupported swapchain image usage");

        const uint32_t families[]{vk.graphicsFamily, vk.presentFamily};
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vk.graphicsFamily != vk.presentFamily)
        {
            info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            info.queueFamilyIndexCount = 2;
            info.pQueueFamilyIndices = families;
        }
        info.preTransform = caps.currentTransform;
        for (auto alpha : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                           VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
        {
            if (caps.supportedCompositeAlpha & alpha)
            {
                info.compositeAlpha = alpha;
                break;
            }
        }
        info.clipped = VK_TRUE;
        info.oldSwapchain = _swapchain;

        VkSwapchainKHR replacement{};
        const auto result = vkCreateSwapchainKHR(vk.device, &info, vk.allocator, &replacement);
        // Passing oldSwapchain retires it even if creation fails.
        reset();
        EX_TRY(checkResult(result, "vkCreateSwapchainKHR"));
        _device = vk.device;
        _allocator = vk.allocator;
        _swapchain = replacement;
        _imageFormat = info.imageFormat;
        _presentMode = info.presentMode;
        _extent = info.imageExtent;
        _canCapture = (info.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;

        auto status = createViews();
        if (!status)
            reset();
        return status;
    }

    Status Swapchain::createViews()
    {
        uint32_t count{};
        EX_TRY(checkResult(vkGetSwapchainImagesKHR(_device, _swapchain, &count, nullptr), "vkGetSwapchainImagesKHR"));
        _images.resize(count);
        if (count)
            EX_TRY(checkResult(vkGetSwapchainImagesKHR(_device, _swapchain, &count, _images.data()), "vkGetSwapchainImagesKHR"));
        if (!count)
            return fail(ErrorKind::Initialization, "Swapchain has no images");

        _images.resize(count);
        _imageViews.resize(count);
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = _imageFormat;
        info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (uint32_t i = 0; i < count; ++i)
        {
            info.image = _images[i];
            EX_ASSIGN(_imageViews[i], CreateImageView(_device, _allocator, info));
        }
        return {};
    }

    void Swapchain::reset()
    {
        for (auto view : _imageViews)
            if (view)
                vkDestroyImageView(_device, view, _allocator);
        if (_swapchain)
            vkDestroySwapchainKHR(_device, _swapchain, _allocator);
        _imageViews.clear();
        _images.clear();
        _swapchain = {};
        _device = {};
        _allocator = nullptr;
        _extent = {};
        _presentMode = {};
        _imageFormat = {};
        _canCapture = false;
    }

    VkResult Swapchain::Present(VkQueue queue, VkSemaphore finished, uint32_t imageIndex) const
    {
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount = 1;
        info.pWaitSemaphores = &finished;
        info.swapchainCount = 1;
        info.pSwapchains = &_swapchain;
        info.pImageIndices = &imageIndex;
        return vkQueuePresentKHR(queue, &info);
    }
} // namespace Eugenix::Vulkan
