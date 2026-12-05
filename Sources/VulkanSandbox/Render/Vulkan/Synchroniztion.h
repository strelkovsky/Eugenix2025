#pragma once

#include <stdexcept>

#include "Vulkan.h"

#undef CreateSemaphore

namespace Eugenix::Vulkan
{
	inline VkSemaphore CreateSemaphore(VkDevice device, const VkAllocationCallbacks* allocator)
	{
		VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		semaphoreInfo.pNext = nullptr;

		VkSemaphore semaphore{};
		if (vkCreateSemaphore(device, &semaphoreInfo, allocator, &semaphore) != VK_SUCCESS)
			throw std::runtime_error("Failed to create semaphore.");

		return semaphore;
	}

	inline VkFence CreateFence(VkDevice device, const VkAllocationCallbacks* allocator, uint32_t flags = 0)
	{
		VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		fenceInfo.pNext = nullptr;
		fenceInfo.flags = flags;

		VkFence fence{};
		if (vkCreateFence(device, &fenceInfo, allocator, &fence) != VK_SUCCESS)
		{
			throw std::runtime_error("Failed to create fence.");
		}

		return fence;
	}
} // namespace Eugenix::Vulkan
