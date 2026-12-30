#include "RenderPass.h"

#include "DeviceInfo.h"
#include "Swapchain.h"

namespace Eugenix::Vulkan
{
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
        _rendering.discard();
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
        if (_rendering.active() || !commands || !_swapchain || image >= _swapchain->ImageCount())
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
            _rendering.beginLegacy(commands, info, _format);
        }
        else
        {
            _screen.extent = _swapchain->Extent();
            _screen.format = _format;
            EX_TRY(_screen.attachSwapchainImage(_swapchain->Images()[image], _swapchain->ImageViews()[image],
                                                BarrierMode::Core));
            EX_TRY(_rendering.begin(commands, {.colors = std::array{&_screen}, .clear = clear}));
        }
        return {};
    }

    Status SwapchainPass::end()
    {
        const auto commands = _rendering._commands;
        if (!_rendering.end())
            return fail(ErrorKind::InvalidState, "No active swapchain pass");
        if (!_pass)
        {
            _screen.transition(commands, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            _screen.detachSwapchainImage();
        }
        return {};
    }
} // namespace Eugenix::Vulkan
