#pragma once

#include <stdexcept>

#include "Vulkan.h"

namespace Eugenix::Vulkan
{
	// TMP
	// Уswapchain - onlyФ pass
	inline VkRenderPass DefaultRenderPass(
		VkDevice device,
		const VkAllocationCallbacks* allocator,
		VkFormat imageFormat)
	{
		const auto colorAttachmentDesc = VkAttachmentDescription
		{
			.flags = 0,
			.format = imageFormat,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			// PRESENT_SRC Ч хотим, чтобы к концу рендер-пасса картинка была в лейауте дл€ презента.
			.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
		};
		
		const auto colorAttachmentRef = VkAttachmentReference
		{
			.attachment = 0,
			.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
		};

		const auto subpassDesc = VkSubpassDescription
		{
			.flags = 0,
			.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
			.inputAttachmentCount = 0,
			.pInputAttachments = nullptr,
			.colorAttachmentCount = 1,
			.pColorAttachments = &colorAttachmentRef,
			.pResolveAttachments = nullptr,
			.pDepthStencilAttachment = nullptr,
			.preserveAttachmentCount = 0,
			.pPreserveAttachments = nullptr
		};

		const auto subpassDependency = VkSubpassDependency
		{
			// VK_SUBPASS_EXTERNAL Ч всЄ, что было до рендер-пасса (например, vkAcquireNextImageKHR и всЄ остальное).
			.srcSubpass = VK_SUBPASS_EXTERNAL,
			// dstSubpass = 0 Ч первый (и единственный) subpass.
			.dstSubpass = 0,
			// srcStageMask = COLOR_ATTACHMENT_OUTPUT, srcAccessMask = None Ч говорим: Упосле всех операций, которые могли писать цвет в это изображение вне рендер-пассаФ.
			.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.srcAccessMask = 0,
			.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			.dependencyFlags = 0
		};

		const auto renderPassInfo = VkRenderPassCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
			.pNext = nullptr,
			.attachmentCount = 1,
			.pAttachments = &colorAttachmentDesc,
			.subpassCount = 1, 
			.pSubpasses = &subpassDesc,
			.dependencyCount = 1,
			.pDependencies = &subpassDependency
		};

		VkRenderPass vkRenderPass{ VK_NULL_HANDLE };
		if (vkCreateRenderPass(device, &renderPassInfo, allocator, &vkRenderPass) != VK_SUCCESS)
			throw std::runtime_error("Failed to create render pass.");

		return vkRenderPass;
	}

	inline VkRenderPass MsaaWithPostProcessPass()
	{
		VkRenderPass vkRenderPass{ VK_NULL_HANDLE };
		//if (vkCreateRenderPass(device, &renderPassInfo, allocator, &vkRenderPass) != VK_SUCCESS)
		//	throw std::runtime_error("Failed to create render pass.");

		return vkRenderPass;
	}
} // namespace Eugenix::Vulkan