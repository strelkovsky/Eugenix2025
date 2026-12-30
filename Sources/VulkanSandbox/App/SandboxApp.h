#pragma once

#include <chrono>
#include <filesystem>
#include <string_view>
#include <vector>

#include "Render/Vulkan/PipelineCache.h"
#include "Render/Vulkan/DeviceFault.h"
#include "Render/Vulkan/VulkanConfig.h"
#include "Render/Vulkan/Swapchain.h"
#include "Render/Vulkan/Vulkan.h"

#include "Engine/CompileConfig.h"
#include "Engine/Core/Platform.h"

#include "SandboxCompileConfig.h"
#include "Window.h"

namespace Eugenix::Vulkan
{
	struct DebugConfig
	{
		bool showRenderStats{ true };
	};

	struct AppConfig
	{
		WindowConfig window;
		VulkanConfig vulkan;
		DebugConfig debug;
	};

	class SandboxApp
	{
	public:
		SandboxApp(const AppConfig& config = {});
		virtual ~SandboxApp() = default;

		int Run(std::string_view sample = {});

	protected:
		virtual Result<> onInit() = 0;
		virtual Result<> onCleanup(bool) { return {}; }
		virtual void onUpdate(float) {}
		virtual Result<> onRender() { return {}; }

		float _fixedStep{};

#if EUGENIX_DEBUG
		static constexpr bool enableValidationLayers = true;
#else
		static constexpr bool enableValidationLayers = false;
#endif
		AppConfig _config{};
		std::chrono::steady_clock::time_point _runStart{};

		Window _window{};

		VkInstance _instance{ VK_NULL_HANDLE };
		VkDebugUtilsMessengerEXT _debugMessenger{};
		bool _debugUtilsEnabled{};
		VkSurfaceKHR _surface{ VK_NULL_HANDLE };

		VkPhysicalDevice _physicalDevice{ VK_NULL_HANDLE };
		VkPhysicalDeviceProperties _deviceProperties{};
		VkPhysicalDeviceMemoryProperties _deviceMemoryProperties{};

		QueueFamilyIndices _queueFamilyIndices{};

		VkDevice _device{ VK_NULL_HANDLE };
		PipelineCache _pipelineCache;
		DeviceFault _fault;
		bool _properties2KHR{};
		VkQueue _graphicsQueue{};
		VkQueue _presentQueue{};

		VkAllocationCallbacks* _allocator{ nullptr };

		Vulkan::Swapchain _swapchain;

	private:
		Result<> initRuntime();
		Result<> runLoop();
		void shutdown(bool clientStarted, Result<>& status, std::string_view sample);

		bool createInstance(const VulkanConfig& config);
		bool createSurface();
		bool selectGpuDevice();
		bool createDevice(VulkanConfig& config, const std::vector<VkExtensionProperties>& extensions);

		std::filesystem::path _faultDirectory;
		bool _diagnostics{}, _checkpoints{};
	};
} // namespace Eugenix::Vulkan
