#pragma once

#include "LegacySampleApp.h"

namespace Eugenix::Vulkan
{
	class ClearAreaApp final : public LegacySampleApp
	{
	private:
		Result<> recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
		{
			// DefaultRenderPass clears its color attachment on load. No pipeline is needed.
			const VkClearValue clearColor{ {{ 0.025f, 0.085f, 0.18f, 1.0f }} };
			VkRenderPassBeginInfo pass{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
			pass.renderPass = _renderPass;
			pass.framebuffer = _swapChainFramebuffers[imageIndex];
			pass.renderArea.extent = _swapchain.Extent();
			pass.clearValueCount = 1;
			pass.pClearValues = &clearColor;

			vkCmdBeginRenderPass(cmdBuffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
			++_stats.passes;
			_ui.draw(cmdBuffer);
			vkCmdEndRenderPass(cmdBuffer);
			return {};
		}
	};
} // namespace Eugenix::Vulkan
