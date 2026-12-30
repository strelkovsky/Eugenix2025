#include "RenderingEncoder.h"

namespace Eugenix::Vulkan
{
    namespace
    {
        VkViewport viewportFor(VkRect2D rect)
        {
            return {float(rect.offset.x), float(rect.offset.y), float(rect.extent.width), float(rect.extent.height), 0, 1};
        }

        bool isDepth(VkFormat format)
        {
            return format == depthFormat || format == VK_FORMAT_D32_SFLOAT;
        }

        Status validate(const RenderTargets& targets, const Texture* first, bool prepared)
        {
            const auto& colors = targets.colors;
            if (!first || !first->extent.width || !first->extent.height || colors.size() > ResourceEvents::maxColors)
                return fail(ErrorKind::InvalidState, "Missing render target or too many color attachments");

            auto compatible = [&](const Texture* image, VkSampleCountFlagBits samples)
            {
                return image && image->view() && image->format && image->slices() == 1 && image->samples == samples &&
                       image->extent.width >= first->extent.width && image->extent.height >= first->extent.height;
            };
            for (auto* color : colors)
            {
                if (!compatible(color, first->samples) || isDepth(color->format) ||
                    (targets.singleFace && color->layers != 6) ||
                    (color->layers == 6 && !color->faceView(targets.face)) ||
                    (prepared && color->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL))
                    return fail(ErrorKind::InvalidState, "Invalid color attachment, face or layout");
            }
            if (auto* depth = targets.depth)
                if (!compatible(depth, first->samples) || !isDepth(depth->format) ||
                    (prepared && depth->layout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL))
                    return fail(ErrorKind::InvalidState, "Invalid depth attachment or layout");
            if (auto* resolve = targets.resolve)
                if (colors.empty() || first->samples == VK_SAMPLE_COUNT_1_BIT ||
                    !compatible(resolve, VK_SAMPLE_COUNT_1_BIT) || resolve->format != first->format ||
                    (prepared && resolve->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL))
                    return fail(ErrorKind::InvalidState, "Invalid multisample resolve target");
            return {};
        }
    }

    Status RenderingEncoder::begin(VkCommandBuffer commands, const RenderTargets& targets,
                                    AttachmentTransitions transitions, std::span<Texture* const> inputs)
    {
        const auto& [colors, depth, resolve, clear, load, preserveDepth, face, singleFace] = targets;
        const auto* first = colors.empty() ? depth : colors.front();
        const bool prepared = transitions == AttachmentTransitions::Prepared;
        if (active() || !commands || (prepared && !inputs.empty()))
            return fail(ErrorKind::InvalidState, "Invalid rendering commands or prepared inputs");
        EX_TRY(validate(targets, first, prepared));
        for (auto* input : inputs)
            if (!input || !input->view())
                return fail(ErrorKind::InvalidState, "Invalid sampled input");

        if (!prepared)
        {
            Texture::Batch batch(commands, transitions == AttachmentTransitions::Batched);
            for (auto* input : inputs)
                batch.add(input, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            for (auto* color : colors)
            {
                if (singleFace)
                    batch.addFace(color, face);
                else
                    batch.add(color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            }
            if (resolve)
                batch.add(resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            if (depth)
                batch.add(depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        }

        RenderTargetFormats formats;
        formats.samples = first->samples;
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent = first->extent;
        info.layerCount = colors.empty() ? depth->layers : 1u;
        VkRenderingAttachmentInfo attachments[ResourceEvents::maxColors]{};
        info.pColorAttachments = attachments;
        for (auto* color : colors)
        {
            const auto slot = info.colorAttachmentCount++;
            formats.formats[slot] = color->format;
            auto& out = attachments[slot];
            out.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            out.imageView = color->layers == 6 ? color->faceView(face) : color->view();
            out.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            out.loadOp = load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
            out.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            if (colors.size() == 1)
                out.clearValue.color = clear;
            if (slot == 0 && resolve)
            {
                out.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
                out.resolveImageView = resolve->view();
                out.resolveImageLayout = resolve->layout;
            }
            ResourceEvents::attachment(commands, slot, color->handle(), load, color->layers == 6 ? face : 0u, 1,
                                       slot == 0 && resolve ? resolve->handle() : VK_NULL_HANDLE);
        }

        VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (depth)
        {
            formats.depth = depth->format;
            z.imageView = depth->view();
            z.imageLayout = depth->layout;
            z.loadOp = (load || preserveDepth) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
            z.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            z.clearValue.depthStencil = {1, 0};
            info.pDepthAttachment = &z;
            if (depth->format == depthFormat)
                info.pStencilAttachment = &z;
            ResourceEvents::attachment(commands, ResourceEvents::depthSlot, depth->handle(),
                                       load || preserveDepth, 0, info.layerCount);
        }
        vkCmdBeginRendering(commands, &info);
        _formats = formats;
        activate(commands, info.renderArea, info.layerCount, false);
        return {};
    }

    void RenderingEncoder::beginLegacy(VkCommandBuffer commands, const VkRenderPassBeginInfo& info, VkFormat format)
    {
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        _formats.formats[0] = format;
        activate(commands, info.renderArea, 1, true);
    }

    void RenderingEncoder::activate(VkCommandBuffer commands, VkRect2D area, uint32_t layers, bool legacy)
    {
        _commands = commands;
        _area = area;
        _layers = layers;
        _legacy = legacy;
        applyViewport(viewportFor(area));
        applyScissor(area);
    }

    void RenderingEncoder::discard()
    {
        _commands = {};
        _formats = {};
        _area = _scissor = {};
        _viewport = {};
        _layers = 0;
        _legacy = false;
    }

    bool RenderingEncoder::end()
    {
        if (!active())
            return false;
        if (_legacy)
            vkCmdEndRenderPass(_commands);
        else
        {
            vkCmdEndRendering(_commands);
            ResourceEvents::endRendering(_commands);
        }
        discard();
        return true;
    }

    bool RenderingEncoder::contains(VkRect2D rect) const
    {
        const auto x = int64_t(rect.offset.x) - _area.offset.x;
        const auto y = int64_t(rect.offset.y) - _area.offset.y;
        return active() && rect.extent.width && rect.extent.height && x >= 0 && y >= 0 &&
               x + rect.extent.width <= _area.extent.width && y + rect.extent.height <= _area.extent.height;
    }

    void RenderingEncoder::applyViewport(VkViewport v)
    {
        if (v.x == _viewport.x && v.y == _viewport.y && v.width == _viewport.width && v.height == _viewport.height &&
            v.minDepth == _viewport.minDepth && v.maxDepth == _viewport.maxDepth)
            return;
        vkCmdSetViewport(_commands, 0, 1, &v);
        _viewport = v;
    }

    void RenderingEncoder::applyScissor(VkRect2D rect)
    {
        if (rect.offset.x == _scissor.offset.x && rect.offset.y == _scissor.offset.y &&
            rect.extent.width == _scissor.extent.width && rect.extent.height == _scissor.extent.height)
            return;
        vkCmdSetScissor(_commands, 0, 1, &rect);
        _scissor = rect;
    }

    Status RenderingEncoder::setViewport(VkViewport v)
    {
        // Keep fractional dimensions for odd-sized previews. A viewport alone leaves the scissor untouched.
        const auto inside = [](float n, float limit) { return n >= 0 && n <= limit; };
        const float w = float(_area.extent.width), h = float(_area.extent.height);
        if (!active() || !(v.width > 0) || v.height == 0 || !inside(v.x, w) || !inside(v.x + v.width, w) ||
            !inside(v.y, h) || !inside(v.y + v.height, h) || !inside(v.minDepth, 1) || !inside(v.maxDepth, 1))
            return fail(ErrorKind::InvalidState, "Invalid pass viewport");
        applyViewport(v);
        return {};
    }

    Status RenderingEncoder::setScissor(VkRect2D rect)
    {
        if (!contains(rect))
            return fail(ErrorKind::InvalidState, "Invalid pass scissor");
        applyScissor(rect);
        return {};
    }

    Status RenderingEncoder::setRegion(VkRect2D rect)
    {
        if (!contains(rect))
            return fail(ErrorKind::InvalidState, "Invalid pass region");
        applyViewport(viewportFor(rect));
        applyScissor(rect);
        return {};
    }

    Status RenderingEncoder::clear(const VkClearAttachment& attachment, VkRect2D rect)
    {
        if (!contains(rect))
            return fail(ErrorKind::InvalidState, "Invalid attachment clear rectangle");
        const auto slot = attachment.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT ?
                          attachment.colorAttachment : ResourceEvents::depthSlot;
        const VkClearRect region{rect, 0, _layers};
        ResourceEvents::clear(_commands, slot);
        vkCmdClearAttachments(_commands, 1, &attachment, 1, &region);
        return {};
    }

    Status RenderingEncoder::clearColor(uint32_t slot, VkClearColorValue value, VkRect2D rect)
    {
        if (slot >= _formats.formats.size() || !_formats.formats[slot])
            return fail(ErrorKind::InvalidState, "Missing color attachment");
        VkClearAttachment attachment{};
        attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        attachment.colorAttachment = slot;
        attachment.clearValue.color = value;
        return clear(attachment, rect);
    }

    Status RenderingEncoder::clearDepth(VkRect2D rect, float value)
    {
        if (!_formats.depth || !(value >= 0 && value <= 1))
            return fail(ErrorKind::InvalidState, "Missing depth attachment or invalid clear depth");
        VkClearAttachment attachment{};
        attachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        attachment.clearValue.depthStencil.depth = value;
        return clear(attachment, rect);
    }

    Status RenderingEncoder::clearStencil(VkRect2D rect, uint32_t value)
    {
        if (_formats.depth != depthFormat)
            return fail(ErrorKind::InvalidState, "Missing stencil attachment");
        VkClearAttachment attachment{};
        attachment.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
        attachment.clearValue.depthStencil.stencil = value;
        return clear(attachment, rect);
    }
} // namespace Eugenix::Vulkan
