#pragma once

#include "RenderingEncoder.h"
#include <vector>

namespace Eugenix::Vulkan
{
    struct Swapchain;

    [[nodiscard]] Result<VkRenderPass> DefaultRenderPass(VkDevice device, const VkAllocationCallbacks* allocator,
                                                       VkFormat imageFormat);

    // One clear/draw/present pass. Detach after draining frames and before replacing swapchain views.
    class SwapchainPass
    {
      public:
        SwapchainPass() = default;
        SwapchainPass(const SwapchainPass&) = delete;
        SwapchainPass& operator=(const SwapchainPass&) = delete;
        ~SwapchainPass() { reset(); }

        Status attach(const VulkanDeviceInfo& vk, const Swapchain& swapchain);
        void detach();
        void reset();
        VkRenderPass renderPass() const { return _pass; }

        Status begin(VkCommandBuffer commands, uint32_t image, VkClearColorValue clear);
        Status end();

      private:
        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkRenderPass _pass{};
        VkFormat _format{};
        std::vector<VkFramebuffer> _framebuffers;
        const Swapchain* _swapchain{};
        Texture _screen;
        RenderingEncoder _rendering;
    };
} // namespace Eugenix::Vulkan
