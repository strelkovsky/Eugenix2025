#pragma once

#include <algorithm>
#include <string_view>
#include <vector>
#include "VulkanConfig.h"
#include "DeviceDispatch.h"

namespace Eugenix::Vulkan
{
	// Borrowed by the application and its tools. Handles belong to VulkanDeviceContext.
	struct VulkanDeviceInfo
	{
		VkInstance instance{};
		VkSurfaceKHR surface{};
		VkPhysicalDevice physicalDevice{};
		VkDevice device{};
		VkAllocationCallbacks* allocator{};

		VkQueue graphicsQueue{};
		VkQueue presentQueue{};
		uint32_t graphicsFamily{ VK_QUEUE_FAMILY_IGNORED };
		uint32_t presentFamily{ VK_QUEUE_FAMILY_IGNORED };

		VkPhysicalDeviceProperties properties{};
		VkPhysicalDeviceMemoryProperties memory{};
		std::vector<VkQueueFamilyProperties> queues;
		// Physical device support and the final vkCreateDevice request are distinct.
		std::vector<VkExtensionProperties> extensions;
		std::vector<std::string_view> enabledExtensions;
		VulkanConfig enabled{};
		DeviceDispatch dispatch{};
		bool debugUtils{}, validation{}, properties2KHR{};

		bool extensionEnabled(std::string_view name) const
		{
			return std::ranges::find(enabledExtensions, name) != enabledExtensions.end();
		}

		bool graphicsSupportsCompute() const
		{
			return graphicsFamily < queues.size() && (queues[graphicsFamily].queueFlags & VK_QUEUE_COMPUTE_BIT);
		}
	};
} // namespace Eugenix::Vulkan
