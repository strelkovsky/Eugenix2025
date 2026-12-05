#pragma once

#include "Render/Vulkan/VulkanCommon.h"

struct FrameData
{
	VkSemaphore imageAvailable{ VK_NULL_HANDLE };
	VkFence inFlight{ VK_NULL_HANDLE };
	VkCommandBuffer commandBuffer{ VK_NULL_HANDLE };
};
