#include "Render/Vulkan/VulkanApp.h"

class ClearColorApp final : public Eugenix::Render::Vulkan::VulkanApp
{
protected:
	void onRender() override
	{
		// Vulkan (C++), фрагмент: clear screen (уже после всей инициализации)
		//vkBeginCommandBuffer(commandBuffer, &beginInfo);

		//VkClearValue clearColor = { {{ 0.2f, 0.3f, 0.4f, 1.0f }} };

		//VkRenderPassBeginInfo renderPassInfo = {};
		//renderPassInfo.renderPass = renderPass;
		//renderPassInfo.framebuffer = framebuffer;
		//renderPassInfo.renderArea.offset = { 0, 0 };
		//renderPassInfo.renderArea.extent = swapchainExtent;
		//renderPassInfo.clearValueCount = 1;
		//renderPassInfo.pClearValues = &clearColor;

		//vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
		//// ... (здесь могла бы быть отрисовка)
		//vkCmdEndRenderPass(commandBuffer);

		//vkEndCommandBuffer(commandBuffer);
	}
};