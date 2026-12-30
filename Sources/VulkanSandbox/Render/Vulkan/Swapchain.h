#pragma once

#include "Result.h"
#include <vector>

namespace Eugenix::Vulkan
{
    struct VulkanDeviceInfo;

    // Owns the swapchain and its views. Images are borrowed from the presentation engine.
    struct Swapchain
    {
        static constexpr int MAX_FRAMES_IN_FLIGHT = 2;

        Swapchain() = default;
        Swapchain(const Swapchain&) = delete;
        Swapchain& operator=(const Swapchain&) = delete;
        ~Swapchain();

        // The caller must drain the queues and release dependent resources before replacement.
        Result<> replace(const VulkanDeviceInfo& vk, VkExtent2D framebuffer);
        void reset();

        VkResult Present(VkQueue presentQueue, VkSemaphore finished, uint32_t imageIndex) const;
        VkSwapchainKHR NativeHandle() const { return _swapchain; }
        VkPresentModeKHR PresentMode() const { return _presentMode; }
        bool CanCapture() const { return _canCapture; }
        VkExtent2D Extent() const { return _extent; }
        VkFormat ImageFormat() const { return _imageFormat; }
        uint32_t ImageCount() const { return static_cast<uint32_t>(_images.size()); }
        const std::vector<VkImage>& Images() const { return _images; }
        const std::vector<VkImageView>& ImageViews() const { return _imageViews; }

      private:
        Result<> createViews();

        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkSwapchainKHR _swapchain{};
        VkPresentModeKHR _presentMode{};
        bool _canCapture{};
        VkExtent2D _extent{};
        VkFormat _imageFormat{};
        std::vector<VkImage> _images;
        std::vector<VkImageView> _imageViews;
    };
} // namespace Eugenix::Vulkan
