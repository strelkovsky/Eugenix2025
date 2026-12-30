#include "RenderPass.h"

#include "DeviceInfo.h"
#include "Swapchain.h"

namespace Eugenix::Vulkan
{
    namespace
    {
        void setViewport(VkCommandBuffer commands, VkRect2D area)
        {
            VkViewport viewport{0, 0, float(area.extent.width), float(area.extent.height), 0, 1};
            vkCmdSetViewport(commands, 0, 1, &viewport);
            vkCmdSetScissor(commands, 0, 1, &area);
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
                return image && image->view && image->format && image->slices() == 1 && image->samples == samples &&
                       image->extent.width >= first->extent.width && image->extent.height >= first->extent.height;
            };
            for (auto* color : colors)
            {
                if (!compatible(color, first->samples) || isDepth(color->format) ||
                    (targets.singleFace && color->layers != 6) ||
                    (color->layers == 6 && (targets.face >= color->faces.size() || !color->faces[targets.face])) ||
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

    Result<RenderTargetFormats> beginRendering(VkCommandBuffer commands, const RenderTargets& targets,
                                              AttachmentTransitions transitions, std::span<Texture* const> inputs)
    {
        const auto& [colors, depth, resolve, clear, load, preserveDepth, face, singleFace] = targets;
        const auto* first = colors.empty() ? depth : colors.front();
        const bool prepared = transitions == AttachmentTransitions::Prepared;
        if (!commands || (prepared && !inputs.empty()))
            return fail(ErrorKind::InvalidState, "Invalid rendering commands or prepared inputs");
        EX_TRY(validate(targets, first, prepared));
        for (auto* input : inputs)
            if (!input || !input->view)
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
            out.imageView = color->layers == 6 ? color->faces[face] : color->view;
            out.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            out.loadOp = load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
            out.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            if (colors.size() == 1)
                out.clearValue.color = clear;
            if (slot == 0 && resolve)
            {
                out.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
                out.resolveImageView = resolve->view;
                out.resolveImageLayout = resolve->layout;
            }
            ResourceEvents::attachment(commands, slot, color->handle(), load, color->layers == 6 ? face : 0u, 1,
                                       slot == 0 && resolve ? resolve->handle() : VK_NULL_HANDLE);
        }

        VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (depth)
        {
            formats.depth = depth->format;
            z.imageView = depth->view;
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
        setViewport(commands, info.renderArea);
        return formats;
    }

    void endRendering(VkCommandBuffer commands)
    {
        vkCmdEndRendering(commands);
        ResourceEvents::endRendering(commands);
    }

    Result<VkRenderPass> DefaultRenderPass(VkDevice device, const VkAllocationCallbacks* allocator, VkFormat imageFormat)
    {
        VkAttachmentDescription color{};
        color.format = imageFormat;
        color.samples = VK_SAMPLE_COUNT_1_BIT;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;

        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = 1;
        info.pAttachments = &color;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        info.dependencyCount = 1;
        info.pDependencies = &dependency;
        VkRenderPass pass{};
        EX_TRY(checkResult(vkCreateRenderPass(device, &info, allocator, &pass), "vkCreateRenderPass"));
        return pass;
    }

    Status SwapchainPass::attach(const VulkanDeviceInfo& vk, const Swapchain& swapchain)
    {
        if (_swapchain || !vk.device || !swapchain.NativeHandle() || !swapchain.ImageCount() ||
            swapchain.ImageCount() != swapchain.ImageViews().size())
            return fail(ErrorKind::InvalidState, "Invalid swapchain pass attachment");

        const bool dynamic = vk.enabled.enableDynamicRendering;
        if (_device != vk.device || _format != swapchain.ImageFormat() || dynamic != (_pass == VK_NULL_HANDLE))
            reset();

        _device = vk.device;
        _allocator = vk.allocator;
        _format = swapchain.ImageFormat();
        if (!dynamic)
        {
            if (!_pass)
                EX_ASSIGN(_pass, DefaultRenderPass(_device, _allocator, _format));
            VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            info.renderPass = _pass;
            info.attachmentCount = 1;
            info.width = swapchain.Extent().width;
            info.height = swapchain.Extent().height;
            info.layers = 1;
            for (const auto& view : swapchain.ImageViews())
            {
                info.pAttachments = &view;
                VkFramebuffer framebuffer{};
                auto status = checkResult(vkCreateFramebuffer(_device, &info, _allocator, &framebuffer), "vkCreateFramebuffer");
                if (!status)
                {
                    detach();
                    return status;
                }
                _framebuffers.push_back(framebuffer);
            }
        }
        _swapchain = &swapchain;
        return {};
    }

    void SwapchainPass::detach()
    {
        _commands = {};
        _screen.detachSwapchainImage();
        for (auto framebuffer : _framebuffers)
            vkDestroyFramebuffer(_device, framebuffer, _allocator);
        _framebuffers.clear();
        _swapchain = nullptr;
    }

    void SwapchainPass::reset()
    {
        detach();
        if (_pass)
            vkDestroyRenderPass(_device, _pass, _allocator);
        _pass = {};
        _format = {};
        _device = {};
        _allocator = nullptr;
    }

    Status SwapchainPass::begin(VkCommandBuffer commands, uint32_t image, VkClearColorValue clear)
    {
        if (_commands || !commands || !_swapchain || image >= _swapchain->ImageCount())
            return fail(ErrorKind::InvalidState, "Invalid swapchain pass or image index");

        if (_pass)
        {
            VkClearValue value{};
            value.color = clear;
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = _pass;
            info.framebuffer = _framebuffers[image];
            info.renderArea.extent = _swapchain->Extent();
            info.clearValueCount = 1;
            info.pClearValues = &value;
            vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
            setViewport(commands, info.renderArea);
        }
        else
        {
            _screen.extent = _swapchain->Extent();
            _screen.format = _format;
            EX_TRY(_screen.attachSwapchainImage(_swapchain->Images()[image], _swapchain->ImageViews()[image],
                                                BarrierMode::Core));
            EX_TRY(beginRendering(commands, {.colors = std::array{&_screen}, .clear = clear}));
        }
        _commands = commands;
        return {};
    }

    Status SwapchainPass::end()
    {
        if (!_commands)
            return fail(ErrorKind::InvalidState, "No active swapchain pass");
        if (_pass)
            vkCmdEndRenderPass(_commands);
        else
        {
            endRendering(_commands);
            _screen.transition(_commands, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            _screen.detachSwapchainImage();
        }
        _commands = {};
        return {};
    }
} // namespace Eugenix::Vulkan
