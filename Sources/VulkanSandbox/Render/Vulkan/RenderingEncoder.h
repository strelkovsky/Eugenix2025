#pragma once

#include "ResourceEvents.h"
#include "Result.h"
#include "Texture.h"

#include <array>
#include <span>

namespace Eugenix::Vulkan
{
    // Borrowed for the duration of RenderingEncoder::begin(). Resolve applies to color slot zero.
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

    // One active pass per encoder. Dynamic state belongs to this recording, including the first full viewport.
    class RenderingEncoder
    {
      public:
        RenderingEncoder() = default;
        RenderingEncoder(const RenderingEncoder&) = delete;
        RenderingEncoder& operator=(const RenderingEncoder&) = delete;

        [[nodiscard]] Status begin(VkCommandBuffer commands, const RenderTargets& targets,
                                   AttachmentTransitions transitions = AttachmentTransitions::Immediate,
                                   std::span<Texture* const> inputs = {});
        bool end();
        bool active() const { return _commands != VK_NULL_HANDLE; }
        const RenderTargetFormats& formats() const { return _formats; }
        VkRect2D area() const { return _area; }
        VkViewport viewport() const { return _viewport; }
        VkRect2D scissor() const { return _scissor; }

        [[nodiscard]] Status setViewport(VkViewport viewport);
        [[nodiscard]] Status setScissor(VkRect2D scissor);
        [[nodiscard]] Status setRegion(VkRect2D rect);

        [[nodiscard]] Status clearColor(uint32_t slot, VkClearColorValue value, VkRect2D rect);
        [[nodiscard]] Status clearDepth(VkRect2D rect, float value = 1.f);
        [[nodiscard]] Status clearStencil(VkRect2D rect, uint32_t value = 0);

      private:
        friend class SwapchainPass;
        void beginLegacy(VkCommandBuffer commands, const VkRenderPassBeginInfo& info, VkFormat format);
        void activate(VkCommandBuffer commands, VkRect2D area, uint32_t layers, bool legacy);
        void discard();
        bool contains(VkRect2D rect) const;
        void applyViewport(VkViewport viewport);
        void applyScissor(VkRect2D rect);
        Status clear(const VkClearAttachment& attachment, VkRect2D rect);

        VkCommandBuffer _commands{};
        RenderTargetFormats _formats;
        VkRect2D _area{}, _scissor{};
        VkViewport _viewport{};
        uint32_t _layers{};
        bool _legacy{};
    };
} // namespace Eugenix::Vulkan
