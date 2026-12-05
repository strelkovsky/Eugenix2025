#pragma once

#include "App/SandboxApp.h"

// Current Anton code

namespace Eugenix::Vulkan
{
	class ClearAreaApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			const uint32_t imageCount = _swapchain.ImageCount();

			readyToPresentPerImage.resize(imageCount);
			readyToRenderPerImage.resize(imageCount);

			for (uint32_t i = 0; i < imageCount; i++)
			{
				const auto semaphoreCreateInfo = VkSemaphoreCreateInfo
				{
					.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
					.pNext = nullptr,
					.flags = {}
				};

				{
					const auto result = vkCreateSemaphore(_device, &semaphoreCreateInfo, nullptr, &readyToPresentPerImage[i]);
					assert(result == VK_SUCCESS);
				}

				{
					const auto result = vkCreateSemaphore(_device, &semaphoreCreateInfo, nullptr, &readyToRenderPerImage[i]);
					assert(result == VK_SUCCESS);
				}
			}

			return true;
		}

		void onCleanup() override
		{
			for (uint32_t i = 0; i < _swapchain.ImageCount(); i++)
			{
				vkDestroySemaphore(_device, readyToPresentPerImage[i], _allocator);
				vkDestroySemaphore(_device, readyToRenderPerImage[i], _allocator);
			}
		}

	private:
		std::vector<VkSemaphore> readyToPresentPerImage;
		std::vector<VkSemaphore> readyToRenderPerImage;
	};
} // namespace Eugenix::Vulkan
