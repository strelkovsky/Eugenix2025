#pragma once

#include "ResourceEvents.h"
#include "Result.h"
#include "Texture.h"

#include <array>
#include <span>
#include <vector>

namespace Eugenix::Vulkan
{
    struct Swapchain;

    // Borrowed for the duration of beginRendering(). Resolve applies to color slot zero.
    struct RenderTargets
    {
        std::span<Texture* const> colors{};
        Texture* depth{};
        Texture* resolve{};
        VkClearColorValue clear{};
        bool load{};
        bool preserveDepth{};
        uint32_t face{};
        bool singleFace{};
    };

    struct RenderTargetFormats
    {
        std::array<VkFormat, ResourceEvents::maxColors> formats{};
        VkFormat depth{};
        VkSampleCountFlagBits samples{VK_SAMPLE_COUNT_1_BIT};
    };

    enum class AttachmentTransitions { Immediate, Batched, Prepared };

    [[nodiscard]] Result<RenderTargetFormats> beginRendering(VkCommandBuffer commands, const RenderTargets& targets,
        AttachmentTransitions transitions = AttachmentTransitions::Immediate, std::span<Texture* const> inputs = {});
    void endRendering(VkCommandBuffer commands);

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
        VkCommandBuffer _commands{};
    };
} // namespace Eugenix::Vulkan
