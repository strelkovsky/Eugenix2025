#pragma once

#include <cassert>
#include <optional>
#include <set>
#include <vector>
#include <chrono>

#include <imgui/imgui.h>

#include "Render/Vulkan/Debug.h"
#include "Render/Vulkan/Swapchain.h"
#include "Render/Vulkan/Vulkan.h"

#include "Engine/CompileConfig.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Platform.h"

#include "SandboxCompileConfig.h"
#include "Window.h"

namespace
{
#if EUGENIX_DEBUG
	const bool enableValidationLayers = true;
#else
	const bool enableValidationLayers = false;
#endif // EUGENIX_DEBUG

	// нужно ли это хранить?
	std::vector<VkExtensionProperties> extensionProperties;

	VkPhysicalDeviceProperties properties{};

	bool extensionSupported( std::string_view name)
	{
		for (const auto& ext : extensionProperties)
		{
			if (name == ext.extensionName)
				return true;
		}
		return false;
	}

	Eugenix::Vulkan::QueueFamilyIndices findQueueFamilies(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface)
	{
		Eugenix::Vulkan::QueueFamilyIndices indices;

		uint32_t queueFamilyCount{ 0 };
		vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);
		std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
		vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());

		int i{ 0 };
		for (const auto& queueFamily : queueFamilies)
		{
			if (queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT)
			{
				indices.graphics = i;
			}

			VkBool32 presentSupport{ false };
			if (vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, i, surface, &presentSupport) == VK_SUCCESS && presentSupport)
			{
				indices.present = i;
			}

			if (indices.IsComplete())
			{
				break;
			}

			++i;
		}

		return indices;
	}

	// timer
	std::chrono::high_resolution_clock::time_point previousTime;
	std::chrono::high_resolution_clock::time_point currentTime;

	// fps
	constexpr const float avgInterval{ 0.5f };
	unsigned              frameCounter{ 0 };
	double                timeCounter{ 0.0 };
	float                 framesPerSecond{ 0.0f };
}

namespace Eugenix::Vulkan
{
	struct VulkanVersion
	{

	};

	// TODO : move to another header
	struct VulkanConfig
	{
		uint32_t apiVersion = VK_API_VERSION_1_0;
		
		// TODO : возможно переделать в вектор FulkanFeatures
		bool enableSamplerAnisotropy{ false };
		bool useTimelineSemaphore{ false };
		bool enableDynamicRendering{ false };
		bool synchronization2{};
		bool drawParameters{};
		bool demoteToHelper{};
		bool waitIdlePerFrame{ true };
		bool cleanupPartialInit{};
		bool descriptorIndexing{};
		VkPhysicalDeviceFeatures features{};

		// swapchain overriders
		std::optional<VkImageUsageFlags> forcedImageUsage = std::nullopt;
		std::optional<VkPresentModeKHR> forcedPresentMode = std::nullopt;
	};

	struct DebugConfig
	{
		bool showFps{ true };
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
		SandboxApp(const AppConfig& config = {})
			: _config(config)
		{
		}

		int Run()
		{
			currentTime = previousTime = std::chrono::high_resolution_clock::now();

			bool clientStarted = false;
			try
			{
				if (!initRuntime())
					throw std::runtime_error("Failed to init Vulkan runtime");
				clientStarted = _config.vulkan.cleanupPartialInit;
				if (!onInit())
					throw std::runtime_error("Failed to init client app");
				clientStarted = true;

				runLoop();
			}
			catch (const std::exception& error)
			{
				LogError("{}", error.what());
				shutdown(clientStarted);
				return EXIT_FAILURE;
			}
			shutdown(clientStarted);
			return EXIT_SUCCESS;
		}

	private:
		void runLoop()
		{
			while (!_window.ShouldClose())
			{
				_window.Update();

				currentTime = std::chrono::high_resolution_clock::now();
				auto deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
				previousTime = currentTime;

				onUpdate(deltaTime);
				onRender();
				
				if (_config.debug.showFps)
				{
					drawFps();
				}

				frameCounter++;
				timeCounter += deltaTime;
				if (timeCounter > avgInterval)
				{
					framesPerSecond = static_cast<float>(frameCounter) / avgInterval;
					frameCounter = 0;
					timeCounter = 0.0;

					//printf("FPS: %f\n", framesPerSecond);
				}

				if (_config.vulkan.waitIdlePerFrame)
					vkDeviceWaitIdle(_device);
			}
		}

		void shutdown(bool clientStarted)
		{
			if (_device)
			{
				vkDeviceWaitIdle(_device);
				if (clientStarted) onCleanup();
				_swapchain.Destroy(_device, _allocator);
				vkDestroyDevice(_device, _allocator);
			}
			if (_surface) vkDestroySurfaceKHR(_instance, _surface, _allocator);
			if (_debugMessenger) DestroyDebugMessenger(_instance, _debugMessenger, _allocator);
			if (_instance) vkDestroyInstance(_instance, _allocator);
			if (_window.GetGLFWWindow()) _window.Shutdown();
		}

	protected:
		virtual bool onInit() { return false; }
		virtual void onCleanup() {};
		virtual void onUpdate(float deltaTime) {};
		virtual void onRender() {};

	//private:
	protected:
		AppConfig _config{};

		Window _window{};

		// TODO : separate to its own classes
		VkInstance _instance{ VK_NULL_HANDLE };
		VkDebugUtilsMessengerEXT _debugMessenger{};
		VkSurfaceKHR _surface{ VK_NULL_HANDLE };

		VkPhysicalDevice _physicalDevice{ VK_NULL_HANDLE };
		//VkPhysicalDeviceProperties _properties{};
		VkPhysicalDeviceMemoryProperties _deviceMemoryProperties;

		QueueFamilyIndices _queueFamilyIndices{};

		VkDevice _device{ VK_NULL_HANDLE };
		VkQueue _graphicsQueue;
		VkQueue _presentQueue;

		VkAllocationCallbacks* _allocator{ nullptr };

		Vulkan::Swapchain _swapchain;

		bool initRuntime()
		{
			if (!_window.Init(_config.window))
				return false;

			if (!createInstance(_config.vulkan))
				return false;

			if (!createSurface())
				return false;

			if (!selectGpuDevice())
				return false;

			if (!_swapchain.Create(
				_physicalDevice, 
				_device, 
				_surface, 
				_window, 
				_queueFamilyIndices, 
				_allocator,
				_config.vulkan.forcedImageUsage,
				_config.vulkan.forcedPresentMode))
				return false;

			return true;
		}
				
		bool checkInstanceVersion(uint32_t requiredVersion)
		{
			uint32_t apiVersion = VK_API_VERSION_1_0;

			const auto vkEnumerateInstanceVersionFn =
				reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));

			if (vkEnumerateInstanceVersionFn)
			{
				if (vkEnumerateInstanceVersionFn(&apiVersion) != VK_SUCCESS)
					throw std::runtime_error("Failed to enumerate instance versions.");
			}
	
			uint32_t const major   { VK_API_VERSION_MAJOR(apiVersion) };
			uint32_t const minor   { VK_API_VERSION_MINOR(apiVersion) };
			uint32_t const patch   { VK_API_VERSION_PATCH(apiVersion) };
			uint32_t const variant { VK_API_VERSION_VARIANT(apiVersion) };

			LogInfo("Detected Vulkan API: {}.{}.{} (variant - {})", major, minor, patch, variant);

			uint32_t const requestedMajor{ VK_API_VERSION_MAJOR(requiredVersion) };
			uint32_t const requestedMinor{ VK_API_VERSION_MINOR(requiredVersion) };

			if (major < requestedMajor || (major == requestedMajor && minor < requestedMinor))
			{
				LogError("Failed to get requested api version: {}.{}. Please update your GPU driver.",
					requestedMajor, requestedMinor);
				return false;
			}

			return true;
		}

		bool extensionSupported2(
			const std::vector<VkExtensionProperties>& extensions,
			std::string_view name)
		{
			return std::ranges::any_of(
				extensions,
				[&](const auto& ext)
				{
					return name == ext.extensionName;
				});
		}

		bool checkInstanceExtensions(std::vector<const char*>& requiredExtensions)
		{
			uint32_t extensionCount = 0;
			if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr) != VK_SUCCESS)
				throw std::runtime_error("Failed to enumerate instance extensions properties.");

			std::vector<VkExtensionProperties> availableExtensions;

			availableExtensions.resize(extensionCount);
			
			if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, availableExtensions.data()) != VK_SUCCESS)
				throw std::runtime_error("Failed to enumerate instance extensions properties.");

			for (const auto& reqExt : requiredExtensions)
			{
				if (!extensionSupported2(availableExtensions, reqExt))
				{
					LogError("Required Vulkan instance extension '{}' is not supported.", reqExt);
					return false;
				}
			}

			return true;
		}

		bool createInstance(const VulkanConfig& config)
		{
			if (!checkInstanceVersion(config.apiVersion))
				return false;

			std::vector<const char*> instanceExtensions = _window.RequiredExtensions();
			//			{
			//			    VK_KHR_SURFACE_EXTENSION_NAME,
			//#if defined(EUGENIX_PLATFORM_WINDOWS)
			//				"VK_KHR_win32_surface"
			//#endif // EUGENIX_PLATFORM_WINDOWS
			//			};

			if (!checkInstanceExtensions(instanceExtensions))
				return false;

			uint32_t layerPropertyCount = 0;
			vkEnumerateInstanceLayerProperties(&layerPropertyCount, nullptr);
			std::vector<VkLayerProperties> layerProperties(layerPropertyCount);
			vkEnumerateInstanceLayerProperties(&layerPropertyCount, layerProperties.data());

			uint32_t extensionPropertyCount = 0;
			vkEnumerateInstanceExtensionProperties(0, &extensionPropertyCount, 0);
			extensionProperties.resize(extensionPropertyCount);
			vkEnumerateInstanceExtensionProperties(0, &extensionPropertyCount, extensionProperties.data());

#ifdef EUGENIX_VULKAN_INFO_OUTPUT
			LogInfo("Instance layers:");
			for (uint32_t i = 0; i < layerPropertyCount; ++i) 
			{
				LogInfo("\t\t{} - {}", layerProperties[i].layerName, layerProperties[i].description);
			}
			
			LogInfo("Instance extensions:");;
			for (uint32_t i = 0; i < extensionPropertyCount; ++i)
			{
				LogInfo("\t\t{}", extensionProperties[i].extensionName);
			}

#endif // EUGENIX_VULKAN_INFO_OUTPUT

			const auto appInfo = VkApplicationInfo
			{
				.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
				.pApplicationName = "VulkanSandbox",
				.applicationVersion = VK_MAKE_VERSION(0, 1, 0),
				.pEngineName = "Eugenix",
				.engineVersion = VK_MAKE_VERSION(0, 1, 0),
				.apiVersion = config.apiVersion
			};



			bool hasDebugUtils = extensionSupported(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

			if (enableValidationLayers)
			{
				if (hasDebugUtils)
				{
					instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
				}
				else
				{
					LogWarn("VK_EXT_debug_utils extension not available");
				}
			}

			if (extensionSupported(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
				instanceExtensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);

			std::vector<const char*> instanceLayers;
			if (enableValidationLayers)
			{
				constexpr auto validation = "VK_LAYER_KHRONOS_validation";
				if (std::ranges::any_of(layerProperties, [](const auto& layer) {
					return std::string_view(layer.layerName) == "VK_LAYER_KHRONOS_validation";
				}))
					instanceLayers.push_back(validation);
				else
					LogWarn("Vulkan validation layer is unavailable");
			}

			auto instanceInfo = VkInstanceCreateInfo
			{
				.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
				.flags = 0,
				.pApplicationInfo = &appInfo,
				.enabledLayerCount = static_cast<uint32_t>(instanceLayers.size()),
				.ppEnabledLayerNames = instanceLayers.data()
			};

#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
			if (extensionSupported(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
			{
				instanceExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
				instanceInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
			}
#endif

			instanceInfo.enabledExtensionCount = static_cast<uint32_t>(instanceExtensions.size());
			instanceInfo.ppEnabledExtensionNames = instanceExtensions.data();

			VkDebugUtilsMessengerCreateInfoEXT debugInfo{};
			if (enableValidationLayers && hasDebugUtils)
			{
				debugInfo = Vulkan::CreateDebugMessengerInfo();
				instanceInfo.pNext = &debugInfo;
			}

			LogInfo("Create Vulkan Instance");
			LogInfo("Requested extensions:");
			for (auto& ext : instanceExtensions)
			{
				LogInfo("\t {} : {}", ext, extensionSupported(ext) ? "\033[32m Supported" : "\033[31m Not Supported");
			}

			auto result = vkCreateInstance(&instanceInfo, _allocator, &_instance);
			if (result != VK_SUCCESS) return false;

			if (enableValidationLayers && hasDebugUtils)
			{
				if (CreateDebugMessenger(_instance, &debugInfo, _allocator, &_debugMessenger) != VK_SUCCESS)
				{
					LogWarn("Failed to create debug messenger");
				}
			}

			return true;
		}

		bool createSurface()
		{
			// Win32 surface
			/*
				VkWin32SurfaceCreateInfoKHR surfaceCreateInfo = { .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
				surfaceCreateInfo.hinstance = (HINSTANCE)platformHandle;
				surfaceCreateInfo.hwnd = (HWND)platformWindow;
				VkResult result = vkCreateWin32SurfaceKHR(m_instance, &surfaceCreateInfo, nullptr, &m_surface);
			*/

			// TODO : заврапить это, чтобы не передавать здесь напрямую glfwwindow
			if (glfwCreateWindowSurface(_instance, _window.GetGLFWWindow(), nullptr, &_surface) != VK_SUCCESS)
			{
				LogError("Failed to create window surface.");
				return false;
			}

			return true;
		}

		bool selectGpuDevice()
		{
			uint32_t count{};
			if (vkEnumeratePhysicalDevices(_instance, &count, nullptr) != VK_SUCCESS || !count)
				return false;

			std::vector<VkPhysicalDevice> devices(count);
			if (vkEnumeratePhysicalDevices(_instance, &count, devices.data()) != VK_SUCCESS)
				return false;

			devices.resize(count);
			std::stable_partition(devices.begin(), devices.end(), [](VkPhysicalDevice device)
			{
				VkPhysicalDeviceProperties info{};
				vkGetPhysicalDeviceProperties(device, &info);
				return info.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
			});

			for (auto device : devices)
			{
				vkGetPhysicalDeviceProperties(device, &properties);
				if (properties.apiVersion < _config.vulkan.apiVersion)
					continue;

				auto families = findQueueFamilies(device, _surface);
				if (!families.IsComplete())
					continue;

				uint32_t extensionCount{};
				if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr) != VK_SUCCESS)
					continue;

				std::vector<VkExtensionProperties> extensions(extensionCount);
				if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, extensions.data()) != VK_SUCCESS ||
					!extensionSupported2(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
					continue;

				VkSurfaceCapabilitiesKHR caps{};
				const auto usage = _config.vulkan.forcedImageUsage.value_or(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
				if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, _surface, &caps) != VK_SUCCESS ||
					(caps.supportedUsageFlags & usage) != usage)
					continue;

				// Optional features negotiated on one adapter must not affect the next candidate.
				auto config = _config.vulkan;
				_physicalDevice = device;
				_queueFamilyIndices = families;
				if (!createDevice(config))
					continue;

				_config.vulkan = config;
				vkGetPhysicalDeviceMemoryProperties(device, &_deviceMemoryProperties);
				LogInfo("GPU: {} (Vulkan {}.{}.{})", properties.deviceName, VK_API_VERSION_MAJOR(properties.apiVersion),
					VK_API_VERSION_MINOR(properties.apiVersion), VK_API_VERSION_PATCH(properties.apiVersion));
				return true;
			}

			LogError("No compatible Vulkan device supports the requested configuration and presentation.");
			return false;
		}

		bool createDevice(VulkanConfig& config)
		{
			std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
			std::set<uint32_t> uniqueQueueFamilies = { _queueFamilyIndices.graphics.value(), _queueFamilyIndices.present.value() };

			float queuePriority = 1.0f;
			for (uint32_t queueFamily : uniqueQueueFamilies)
			{
				VkDeviceQueueCreateInfo queueCreateInfo{};
				queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
				queueCreateInfo.queueFamilyIndex = queueFamily;
				queueCreateInfo.queueCount = 1;
				queueCreateInfo.pQueuePriorities = &queuePriority;

				queueCreateInfos.push_back(queueCreateInfo);
			}

			VkPhysicalDeviceFeatures2 deviceFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
			deviceFeatures.pNext = nullptr;
			deviceFeatures.features = config.features;
			deviceFeatures.features.samplerAnisotropy = config.enableSamplerAnisotropy;

			VkPhysicalDeviceDynamicRenderingFeatures dynamicRenderingFeat = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
			VkPhysicalDeviceTimelineSemaphoreFeatures timeLineSemaphoresFeat = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES };

			auto chain = [&](void* node)
			{
				auto* base = reinterpret_cast<VkBaseOutStructure*>(node);
				base->pNext = reinterpret_cast<VkBaseOutStructure*>(deviceFeatures.pNext);
				deviceFeatures.pNext = node;
			};

			VkPhysicalDeviceSynchronization2Features sync{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES };
			VkPhysicalDeviceDescriptorIndexingFeatures indexing{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES };
			VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures demote{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES };
			VkPhysicalDeviceShaderDrawParametersFeatures drawParameters{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES };
			if (config.drawParameters)
			{
				drawParameters.shaderDrawParameters = VK_TRUE;
				chain(&drawParameters);
			}
			if (config.demoteToHelper)
			{
				demote.shaderDemoteToHelperInvocation = VK_TRUE;
				chain(&demote);
			}
			if (config.synchronization2)
			{
				sync.synchronization2 = VK_TRUE;
				chain(&sync);
			}
			if (config.descriptorIndexing)
			{
				VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				available.pNext = &indexing;
				vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);
				config.descriptorIndexing = indexing.shaderSampledImageArrayNonUniformIndexing == VK_TRUE;
				if (config.descriptorIndexing)
				{
					indexing = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES };
					indexing.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
					chain(&indexing);
				}
			}
			if (config.enableDynamicRendering)
			{
				dynamicRenderingFeat.dynamicRendering = VK_TRUE;
				chain(&dynamicRenderingFeat);
			}
			if (config.useTimelineSemaphore)
			{
				timeLineSemaphoresFeat.timelineSemaphore = VK_TRUE;
				chain(&timeLineSemaphoresFeat);
			}

			const std::vector<const char*> deviceExtensions =
			{
				VK_KHR_SWAPCHAIN_EXTENSION_NAME
			};

			auto createInfo = VkDeviceCreateInfo
			{
				.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
				.pNext = config.apiVersion >= VK_API_VERSION_1_1 ? &deviceFeatures : nullptr,
				.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size()),
				.pQueueCreateInfos = queueCreateInfos.data(),
				.enabledLayerCount = 0,
				.ppEnabledLayerNames = nullptr,
				.enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
				.ppEnabledExtensionNames = deviceExtensions.data(),
				.pEnabledFeatures = config.apiVersion < VK_API_VERSION_1_1 ? &deviceFeatures.features : nullptr
			};

			VkDevice device{};
			const auto result = vkCreateDevice(_physicalDevice, &createInfo, _allocator, &device);
			if (result != VK_SUCCESS)
			{
				LogWarn("vkCreateDevice failed on {} with VkResult {}", properties.deviceName, int(result));
				return false;
			}
			_device = device;

			vkGetDeviceQueue(_device, _queueFamilyIndices.graphics.value(), 0, &_graphicsQueue);
			vkGetDeviceQueue(_device, _queueFamilyIndices.present.value(), 0, &_presentQueue);

			return true;
		}

		inline uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags memoryProperties)
		{
			for (uint32_t i = 0; i < _deviceMemoryProperties.memoryTypeCount; i++)
			{
				// Check if required memory type is allowed
				if ((typeFilter & (1 << i)) &&
					// Check if required properties are satisfied
					(_deviceMemoryProperties.memoryTypes[i].propertyFlags & memoryProperties) == memoryProperties)
					return i;
			}

			throw std::runtime_error("failed to find suitable memory type!");
		}

		void drawFps()
		{
			return;

			if (const ImGuiViewport* v = ImGui::GetMainViewport())
			{
				ImGui::SetNextWindowPos({ v->WorkPos.x + v->WorkSize.x - 15.0f, v->WorkPos.y + 15.0f }, ImGuiCond_Always, { 1.0f, 0.0f });
			}
			ImGui::SetNextWindowBgAlpha(0.30f);
			ImGui::SetNextWindowSize(ImVec2(ImGui::CalcTextSize("FPS : _______").x, 0));
			if (ImGui::Begin("##FPS", nullptr,
				ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
				ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove))
			{
				ImGui::Text("FPS : %i", (int)framesPerSecond);
				ImGui::Text("Ms  : %.1f", framesPerSecond > 0 ? 1000.0 / framesPerSecond : 0);
			}
			ImGui::End();
		}
	};
} // namespace Eugenix::Vulkan
