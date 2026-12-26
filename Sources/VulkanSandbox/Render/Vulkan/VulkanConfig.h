#pragma once

#include <optional>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
	struct VulkanConfig
	{
		uint32_t apiVersion = VK_API_VERSION_1_0;

		bool enableSamplerAnisotropy{ false };
		bool useTimelineSemaphore{ false };
		bool enableDynamicRendering{ false };
		bool synchronization2{};
		bool drawParameters{};
		bool demoteToHelper{};
		bool optionalMultiDrawIndirect{};
		bool optionalIndirectFirstInstance{};
		bool optionalTextureCompressionBC{};
		bool optionalSamplerAnisotropy{};
		bool drawIndirectCount{};
		bool waitIdlePerFrame{ true };
		bool cleanupPartialInit{};
		bool descriptorIndexing{};
		bool shaderFloat16{};
		uint32_t fp16VectorWidth{};
		VkShaderStageFlagBits fp16VectorStage = VK_SHADER_STAGE_COMPUTE_BIT;
		bool vectorDeviceScope{};
		bool meshShader{};
		bool taskShader{};
		bool meshShaderQueries{};
		bool meshShaderNarrowStorage{};
		bool memoryBudget{};
		bool rayQuery{};
		bool opacityMicromap{};
		bool clusterAcceleration{};
		bool descriptorHeap{};
		bool pipelineFeedback{};
		VkPhysicalDeviceFeatures features{};

		// swapchain overriders
		std::optional<VkImageUsageFlags> forcedImageUsage = std::nullopt;
		std::optional<VkPresentModeKHR> forcedPresentMode = std::nullopt;
	};
} // namespace Eugenix::Vulkan
