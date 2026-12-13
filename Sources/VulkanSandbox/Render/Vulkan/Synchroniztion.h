#pragma once

#include "Result.h"

#include "Vulkan.h"

#undef CreateSemaphore

namespace Eugenix::Vulkan
{
	[[nodiscard]] inline Result<VkSemaphore> CreateSemaphore(VkDevice device, const VkAllocationCallbacks* allocator)
	{
		VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		semaphoreInfo.pNext = nullptr;

		VkSemaphore semaphore{};
		EX_TRY(checkResult(vkCreateSemaphore(device, &semaphoreInfo, allocator, &semaphore), "vkCreateSemaphore"));

		return semaphore;
	}

	[[nodiscard]] inline Result<VkFence> CreateFence(VkDevice device, const VkAllocationCallbacks* allocator, uint32_t flags = 0)
	{
		VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		fenceInfo.pNext = nullptr;
		fenceInfo.flags = flags;

		VkFence fence{};
		if (vkCreateFence(device, &fenceInfo, allocator, &fence) != VK_SUCCESS)
		{
			return fail(ErrorKind::InvalidState, "Failed to create fence.");
		}

		return fence;
	}
} // namespace Eugenix::Vulkan
