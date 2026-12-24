#pragma once

#include <cassert>
#include <optional>
#include <set>
#include <vector>
#include <chrono>

#include "Render/Vulkan/Debug.h"
#include "Render/Vulkan/PipelineCache.h"
#include "Render/Vulkan/DeviceFault.h"
#include "Render/Vulkan/CooperativeVector.h"
#include "Render/Vulkan/Environment.h"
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
		bool optionalMultiDrawIndirect{};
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
		SandboxApp(const AppConfig& config = {})
			: _config(config)
		{
		}

		int Run(std::string_view sample = {})
		{
			_runStart = std::chrono::steady_clock::now();
			auto status = initRuntime();
			bool cleanup = false;
			if (status)
			{
				status = onInit();
				cleanup = status || _config.vulkan.cleanupPartialInit;
			}
			if (status)
				status = runLoop();

			shutdown(cleanup, status, sample.empty() ? std::string_view(_config.window.title) : sample);
			if (!status)
			{
				const auto& error = status.error();
				if (error.result == VK_SUCCESS)
					LogError("{}", error.message);
				else
					LogError("{} failed, VkResult = {}", error.message, int(error.result));
				return EXIT_FAILURE;
			}
			return EXIT_SUCCESS;
		}

	private:
		Result<> runLoop()
		{
			auto previousTime = std::chrono::steady_clock::now();
			while (!_window.ShouldClose())
			{
				_window.Update();

				const auto currentTime = std::chrono::steady_clock::now();
				auto deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
				previousTime = currentTime;

				onUpdate(deltaTime);
				EX_TRY(onRender());
				
				if (_config.vulkan.waitIdlePerFrame)
					EX_TRY(checkResult(vkDeviceWaitIdle(_device), "vkDeviceWaitIdle"));
			}
			return {};
		}

		void shutdown(bool clientStarted, Result<>& status, std::string_view sample)
		{
			if (_device)
			{
				// Capture the original operation before a second failure during shutdown can mask it.
				if (!status)
					_fault.capture(status.error().result, status.error().message, sample, properties, _faultDirectory);

				const auto idle = vkDeviceWaitIdle(_device);
				if (idle != VK_SUCCESS && !_fault.lost())
				{
					_fault.capture(idle, "vkDeviceWaitIdle (shutdown)", sample, properties, _faultDirectory);
					if (status || idle == VK_ERROR_DEVICE_LOST)
						status = checkResult(idle, "vkDeviceWaitIdle (shutdown)");
				}

				if (clientStarted) onCleanup();
				_pipelineCache.destroy(idle == VK_SUCCESS && !_fault.lost() && clientStarted);
				_swapchain.Destroy(_device, _allocator);
				vkDestroyDevice(_device, _allocator);
			}
			if (_surface) vkDestroySurfaceKHR(_instance, _surface, _allocator);
			if (_debugMessenger) DestroyDebugMessenger(_instance, _debugMessenger, _allocator);
			if (_instance) vkDestroyInstance(_instance, _allocator);
			if (_window.GetGLFWWindow()) _window.Shutdown();
		}

	protected:
		virtual Result<> onInit() = 0;
		virtual void onCleanup() {};
		virtual void onUpdate(float deltaTime) {};
		virtual Result<> onRender() { return {}; }

	//private:
	protected:
		AppConfig _config{};
		std::chrono::steady_clock::time_point _runStart{};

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
		PipelineCache _pipelineCache;
		DeviceFault _fault;
		std::filesystem::path _faultDirectory;
		bool _diagnostics{}, _checkpoints{}, _properties2KHR{};
		VkQueue _graphicsQueue;
		VkQueue _presentQueue;

		VkAllocationCallbacks* _allocator{ nullptr };

		Vulkan::Swapchain _swapchain;

		Result<> initRuntime()
		{
			const auto mode = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT");
			if (!mode.empty() && mode != L"off" && mode != L"on" && mode != L"checkpoints")
				return fail(ErrorKind::Initialization, "EUGENIX_VK_DEVICE_FAULT must be off, on or checkpoints");
			_diagnostics = mode != L"off";
			_checkpoints = mode == L"checkpoints";
			if (_diagnostics)
			{
				_faultDirectory = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT_DIR");
				if (_faultDirectory.empty())
				{
					_faultDirectory = environmentVariable(L"LOCALAPPDATA");
					if (!_faultDirectory.empty())
						_faultDirectory /= L"Eugenix/VulkanSandbox/DeviceFaults";
				}
			}

			if (!_window.Init(_config.window))
				return fail(ErrorKind::Initialization, "Window initialization failed");
			if (!createInstance(_config.vulkan))
				return fail(ErrorKind::Initialization, "Vulkan instance creation failed");
			if (!createSurface())
				return fail(ErrorKind::Initialization, "Window surface creation failed");
			if (!selectGpuDevice())
				return fail(ErrorKind::Unsupported, "No suitable Vulkan device");

			EX_TRY(_pipelineCache.init(_device, properties, _config.vulkan.pipelineFeedback, _allocator));
			return _swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices,
				_allocator, _config.vulkan.forcedImageUsage, _config.vulkan.forcedPresentMode);
		}

		bool checkInstanceVersion(uint32_t requiredVersion)
		{
			uint32_t apiVersion = VK_API_VERSION_1_0;

			const auto vkEnumerateInstanceVersionFn =
				reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));

			if (vkEnumerateInstanceVersionFn)
			{
				if (vkEnumerateInstanceVersionFn(&apiVersion) != VK_SUCCESS)
					return false;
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
				return false;

			std::vector<VkExtensionProperties> availableExtensions;

			availableExtensions.resize(extensionCount);
			
			if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, availableExtensions.data()) != VK_SUCCESS)
				return false;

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
			{
				instanceExtensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
				_properties2KHR = config.apiVersion < VK_API_VERSION_1_1;
			}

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
				if (config.optionalMultiDrawIndirect || config.optionalTextureCompressionBC || config.optionalSamplerAnisotropy)
				{
					VkPhysicalDeviceFeatures supported{};
					if (config.optionalMultiDrawIndirect && config.apiVersion >= VK_API_VERSION_1_2)
					{
						VkPhysicalDeviceVulkan12Features v12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
						VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
						available.pNext = &v12;
						vkGetPhysicalDeviceFeatures2(device, &available);
						supported = available.features;
						config.drawIndirectCount = supported.multiDrawIndirect && v12.drawIndirectCount;
					}
					else
						vkGetPhysicalDeviceFeatures(device, &supported);
					if (config.optionalSamplerAnisotropy)
						config.enableSamplerAnisotropy = supported.samplerAnisotropy;
					if (config.optionalTextureCompressionBC)
						config.features.textureCompressionBC = supported.textureCompressionBC;
					if (config.optionalMultiDrawIndirect)
					{
						config.features.multiDrawIndirect = supported.multiDrawIndirect;
						if (config.descriptorIndexing)
							config.features.drawIndirectFirstInstance = supported.drawIndirectFirstInstance;
					}
				}
				config.meshShader = config.meshShader && config.apiVersion >= VK_API_VERSION_1_2 &&
					extensionSupported2(extensions, VK_EXT_MESH_SHADER_EXTENSION_NAME);
				config.taskShader = config.meshShader && config.taskShader;
				config.meshShaderQueries = config.meshShader && config.meshShaderQueries;
				config.meshShaderNarrowStorage = config.meshShader && config.meshShaderNarrowStorage;
				config.rayQuery = config.rayQuery && config.apiVersion >= VK_API_VERSION_1_2 &&
					extensionSupported2(extensions, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
					extensionSupported2(extensions, VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
					extensionSupported2(extensions, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
				config.clusterAcceleration = config.clusterAcceleration && config.rayQuery &&
					extensionSupported2(extensions, VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME);
				config.opacityMicromap = config.opacityMicromap && config.rayQuery &&
					config.apiVersion >= VK_API_VERSION_1_3 && config.synchronization2 &&
					extensionSupported2(extensions, VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
#ifdef VK_EXT_descriptor_heap
				config.descriptorHeap = config.descriptorHeap && config.apiVersion >= VK_API_VERSION_1_3 &&
					extensionSupported2(extensions, VK_KHR_MAINTENANCE_5_EXTENSION_NAME) &&
					extensionSupported2(extensions, VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
#else
				config.descriptorHeap = false;
#endif
				config.pipelineFeedback = config.apiVersion >= VK_API_VERSION_1_3 ||
					extensionSupported2(extensions, VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME);
				config.memoryBudget = config.memoryBudget &&
					extensionSupported2(extensions, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
				_physicalDevice = device;
				_queueFamilyIndices = families;
				if (!createDevice(config, extensions))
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

		bool createDevice(VulkanConfig& config, const std::vector<VkExtensionProperties>& extensions)
		{
			std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
			std::set<uint32_t> uniqueQueueFamilies = { *_queueFamilyIndices.graphics, *_queueFamilyIndices.present };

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
			VkPhysicalDeviceVulkan12Features v12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
			if (config.drawIndirectCount)
			{
				v12.drawIndirectCount = VK_TRUE;
				chain(&v12);
			}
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
				// Features promoted to Vulkan 1.2 must not appear twice in the device chain.
				if (config.descriptorIndexing && config.drawIndirectCount)
					v12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
				else if (config.descriptorIndexing)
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
			if (config.useTimelineSemaphore && config.drawIndirectCount)
				v12.timelineSemaphore = VK_TRUE;
			else if (config.useTimelineSemaphore)
			{
				timeLineSemaphoresFeat.timelineSemaphore = VK_TRUE;
				chain(&timeLineSemaphoresFeat);
			}

			std::vector<const char*> deviceExtensions =
			{
				VK_KHR_SWAPCHAIN_EXTENSION_NAME
			};
			if (config.pipelineFeedback && config.apiVersion < VK_API_VERSION_1_3)
				deviceExtensions.push_back(VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME);
			if (config.memoryBudget)
				deviceExtensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);

			VkPhysicalDeviceBufferDeviceAddressFeatures address{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
			VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
			VkPhysicalDeviceRayQueryFeaturesKHR queries{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
			VkPhysicalDeviceClusterAccelerationStructureFeaturesNV clusters{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_FEATURES_NV };
			VkPhysicalDeviceOpacityMicromapFeaturesEXT opacity{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT };
			if (config.rayQuery)
			{
				VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				available.pNext = &queries;
				queries.pNext = &acceleration;
				acceleration.pNext = &address;
				if (config.opacityMicromap)
					address.pNext = &opacity;
				if (config.clusterAcceleration)
				{
					clusters.pNext = address.pNext;
					address.pNext = &clusters;
				}
				vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);
				config.rayQuery = queries.rayQuery && acceleration.accelerationStructure && address.bufferDeviceAddress;
				config.opacityMicromap = config.opacityMicromap && config.rayQuery && opacity.micromap;
				config.clusterAcceleration = config.clusterAcceleration && config.rayQuery && clusters.clusterAccelerationStructure;
				if (config.rayQuery)
				{
					acceleration = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
					acceleration.accelerationStructure = VK_TRUE;
					chain(&acceleration);
					chain(&queries);
					if (config.clusterAcceleration)
					{
						chain(&clusters);
						deviceExtensions.push_back(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME);
					}
					if (config.opacityMicromap)
					{
						opacity = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT };
						opacity.micromap = VK_TRUE;
						chain(&opacity);
						deviceExtensions.push_back(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
					}
					deviceExtensions.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
					deviceExtensions.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
					deviceExtensions.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
				}
			}

#ifdef VK_EXT_descriptor_heap
			VkPhysicalDeviceDescriptorHeapFeaturesEXT heaps{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT };
			VkPhysicalDeviceMaintenance5FeaturesKHR maintenance{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR };
			if (config.descriptorHeap)
			{
				VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				available.pNext = &heaps;
				heaps.pNext = &maintenance;
				maintenance.pNext = &address;
				address.pNext = nullptr;
				vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);
				config.descriptorHeap = heaps.descriptorHeap && maintenance.maintenance5 && address.bufferDeviceAddress;
				if (config.descriptorHeap)
				{
					heaps.descriptorHeapCaptureReplay = VK_FALSE;
					chain(&heaps);
					chain(&maintenance);
					deviceExtensions.push_back(VK_KHR_MAINTENANCE_5_EXTENSION_NAME);
					deviceExtensions.push_back(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
				}
			}
#endif
			if (config.rayQuery || config.descriptorHeap)
			{
				if (config.drawIndirectCount)
					v12.bufferDeviceAddress = VK_TRUE;
				else
				{
					address = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
					address.bufferDeviceAddress = VK_TRUE;
					chain(&address);
				}
			}

			VkPhysicalDeviceMeshShaderFeaturesEXT mesh{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
			VkPhysicalDevice8BitStorageFeatures storage8{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES };
			VkPhysicalDevice16BitStorageFeatures storage16{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES };
			if (config.meshShader)
			{
				if (config.meshShaderNarrowStorage)
				{
					mesh.pNext = &storage8;
					storage8.pNext = &storage16;
				}
				VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				available.pNext = &mesh;
				vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);
				config.meshShader = mesh.meshShader == VK_TRUE;
				config.meshShaderNarrowStorage = config.meshShaderNarrowStorage && config.meshShader &&
					storage8.storageBuffer8BitAccess && storage16.storageBuffer16BitAccess;
				if (config.meshShaderNarrowStorage)
				{
					// Only enable SSBO access. Vulkan 1.2 already carries the 8-bit flag when chained.
					storage16 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES };
					storage16.storageBuffer16BitAccess = VK_TRUE;
					chain(&storage16);
					if (config.drawIndirectCount)
						v12.storageBuffer8BitAccess = VK_TRUE;
					else
					{
						storage8 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES };
						storage8.storageBuffer8BitAccess = VK_TRUE;
						chain(&storage8);
					}
				}
				config.meshShaderQueries = config.meshShader && config.meshShaderQueries && mesh.meshShaderQueries;
				config.taskShader = config.taskShader && config.meshShader && mesh.taskShader &&
					available.features.vertexPipelineStoresAndAtomics;
				if (config.meshShader)
				{
					mesh = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
					mesh.meshShader = VK_TRUE;
					mesh.meshShaderQueries = config.meshShaderQueries;
					if (config.taskShader)
					{
						mesh.taskShader = VK_TRUE;
						deviceFeatures.features.vertexPipelineStoresAndAtomics = VK_TRUE;
					}
					chain(&mesh);
					deviceExtensions.push_back(VK_EXT_MESH_SHADER_EXTENSION_NAME);
				}
			}

			VkPhysicalDeviceShaderFloat16Int8Features halfMath{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES };
			VkPhysicalDeviceVulkanMemoryModelFeatures memoryModel{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES };
			VkPhysicalDeviceCooperativeVectorFeaturesNV vectors{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_VECTOR_FEATURES_NV };
			if (config.shaderFloat16 && config.apiVersion >= VK_API_VERSION_1_2)
			{
				VkPhysicalDeviceVulkan12Features support{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
				VkPhysicalDeviceFeatures2 available{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &support };
				if (config.fp16VectorWidth && extensionSupported2(extensions, VK_NV_COOPERATIVE_VECTOR_EXTENSION_NAME))
					support.pNext = &vectors;
				vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);

				config.shaderFloat16 = support.shaderFloat16 == VK_TRUE;
				if (config.shaderFloat16 && config.drawIndirectCount)
					v12.shaderFloat16 = VK_TRUE;
				else if (config.shaderFloat16)
				{
					halfMath.shaderFloat16 = VK_TRUE;
					chain(&halfMath);
				}

				if (config.shaderFloat16 && vectors.cooperativeVector && support.vulkanMemoryModel &&
					(!config.vectorDeviceScope || support.vulkanMemoryModelDeviceScope) &&
					supportsFp16Product(_instance, _physicalDevice, config.fp16VectorWidth, config.fp16VectorStage))
				{
					// glslc emits OpMemoryModel Logical Vulkan for cooperative vector operations.
					if (config.drawIndirectCount)
					{
						v12.vulkanMemoryModel = VK_TRUE;
						v12.vulkanMemoryModelDeviceScope = config.vectorDeviceScope;
					}
					else
					{
						memoryModel.vulkanMemoryModel = VK_TRUE;
						memoryModel.vulkanMemoryModelDeviceScope = config.vectorDeviceScope;
						chain(&memoryModel);
					}
					vectors.cooperativeVectorTraining = VK_FALSE;
					chain(&vectors);
					deviceExtensions.push_back(VK_NV_COOPERATIVE_VECTOR_EXTENSION_NAME);
				}
				else
					config.fp16VectorWidth = 0;
			}
			else
			{
				config.shaderFloat16 = false;
				config.fp16VectorWidth = 0;
			}

			// Append diagnostics last so a driver rejecting the optional features can retry
			// the original creation request without changing the renderer feature chain.
			const auto baseCount = deviceExtensions.size();
			auto* baseChain = deviceFeatures.pNext;
			VkPhysicalDeviceFaultFeaturesEXT fault{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
			const bool canQuery = config.apiVersion >= VK_API_VERSION_1_1 || _properties2KHR;
			if (_diagnostics && canQuery && extensionSupported2(extensions, VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
			{
				VkPhysicalDeviceFeatures2 available{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
				available.pNext = &fault;
				if (_properties2KHR)
				{
					auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2KHR>(
						vkGetInstanceProcAddr(_instance, "vkGetPhysicalDeviceFeatures2KHR"));
					if (query)
						query(_physicalDevice, &available);
				}
				else
					vkGetPhysicalDeviceFeatures2(_physicalDevice, &available);

				if (fault.deviceFault)
				{
					deviceExtensions.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
					chain(&fault);
				}
			}
			bool checkpoints = _checkpoints && canQuery &&
				extensionSupported2(extensions, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME);
			if (checkpoints)
				deviceExtensions.push_back(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME);

			auto createInfo = VkDeviceCreateInfo
			{
				.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
				.pNext = config.apiVersion >= VK_API_VERSION_1_1 ? static_cast<void*>(&deviceFeatures) : (fault.deviceFault ? &fault : nullptr),
				.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size()),
				.pQueueCreateInfos = queueCreateInfos.data(),
				.enabledLayerCount = 0,
				.ppEnabledLayerNames = nullptr,
				.enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
				.ppEnabledExtensionNames = deviceExtensions.data(),
				.pEnabledFeatures = config.apiVersion < VK_API_VERSION_1_1 ? &deviceFeatures.features : nullptr
			};

			VkDevice device{};
			auto result = vkCreateDevice(_physicalDevice, &createInfo, _allocator, &device);
			if (deviceExtensions.size() != baseCount && (result == VK_ERROR_FEATURE_NOT_PRESENT ||
				result == VK_ERROR_EXTENSION_NOT_PRESENT || result == VK_ERROR_INITIALIZATION_FAILED))
			{
				LogWarn("Retrying device creation without optional fault diagnostics ({})", int(result));
				deviceFeatures.pNext = baseChain;
				if (config.apiVersion < VK_API_VERSION_1_1)
					createInfo.pNext = nullptr;
				createInfo.enabledExtensionCount = uint32_t(baseCount);
				fault.deviceFault = VK_FALSE;
				checkpoints = false;
				result = vkCreateDevice(_physicalDevice, &createInfo, _allocator, &device);
			}
			if (result != VK_SUCCESS)
			{
				LogWarn("vkCreateDevice failed on {} with VkResult {}", properties.deviceName, int(result));
				return false;
			}
			_device = device;

			vkGetDeviceQueue(_device, *_queueFamilyIndices.graphics, 0, &_graphicsQueue);
			vkGetDeviceQueue(_device, *_queueFamilyIndices.present, 0, &_presentQueue);

			DeviceFault::Functions api;
			if (fault.deviceFault)
				api.query = reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(vkGetDeviceProcAddr(_device, "vkGetDeviceFaultInfoEXT"));
			if (checkpoints)
			{
				api.mark = reinterpret_cast<PFN_vkCmdSetCheckpointNV>(vkGetDeviceProcAddr(_device, "vkCmdSetCheckpointNV"));
				api.checkpoints = reinterpret_cast<PFN_vkGetQueueCheckpointDataNV>(
					vkGetDeviceProcAddr(_device, "vkGetQueueCheckpointDataNV"));
				if (!api.mark || !api.checkpoints)
				{
					api.mark = nullptr;
					api.checkpoints = nullptr;
				}
			}
			_fault.attach(_device, _graphicsQueue, api, api.query && fault.deviceFaultVendorBinary);

			return true;
		}
	};
} // namespace Eugenix::Vulkan
