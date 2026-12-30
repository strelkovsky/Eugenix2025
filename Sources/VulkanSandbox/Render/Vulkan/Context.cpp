#include "Context.h"

#include "Environment.h"
#include "App/Window.h"
#include "Engine/CompileConfig.h"

#include "Render/Vulkan/Debug.h"
#include "Render/Vulkan/CooperativeVector.h"
#include "Engine/Core/Log.h"
#include <algorithm>
#include <set>

namespace Eugenix::Vulkan
{
	namespace
	{
		QueueFamilyIndices findQueueFamilies(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface,
			std::vector<VkQueueFamilyProperties>& queueFamilies)
		{
			QueueFamilyIndices indices;

			uint32_t queueFamilyCount{ 0 };
			vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);
			queueFamilies.resize(queueFamilyCount);
			vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());
			queueFamilies.resize(queueFamilyCount);

			uint32_t i{};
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

		bool supportsExtension(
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
	} // namespace

	VulkanDeviceContext::~VulkanDeviceContext()
	{
		destroy();
	}

	Result<DeviceDiagnostics> VulkanDeviceContext::diagnosticsFromEnvironment()
	{
		const auto mode = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT");
		if (mode.empty() || mode == L"on")
			return DeviceDiagnostics::Fault;
		if (mode == L"off")
			return DeviceDiagnostics::Off;
		if (mode == L"checkpoints")
			return DeviceDiagnostics::Checkpoints;
		return fail(ErrorKind::Initialization, "EUGENIX_VK_DEVICE_FAULT must be off, on or checkpoints");
	}

	Result<> VulkanDeviceContext::initialize(const Window& window, const VulkanConfig& request,
		DeviceDiagnostics diagnostics, VkAllocationCallbacks* allocator)
	{
		if (_info.instance)
			return fail(ErrorKind::InvalidState, "Vulkan device context already initialized");
		if (!window.GetGLFWWindow())
			return fail(ErrorKind::InvalidState, "Vulkan device context requires a window");

		_info.allocator = allocator;
		if (diagnostics != DeviceDiagnostics::Off)
		{
			_faultDirectory = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT_DIR");
			if (_faultDirectory.empty())
			{
				_faultDirectory = environmentVariable(L"LOCALAPPDATA");
				if (!_faultDirectory.empty())
					_faultDirectory /= L"Eugenix/VulkanSandbox/DeviceFaults";
			}
		}

		auto status = createInstance(window, request.apiVersion);
		if (status)
		{
			VkSurfaceKHR surface{};
			status = checkResult(glfwCreateWindowSurface(_info.instance, window.GetGLFWWindow(), allocator, &surface),
				"glfwCreateWindowSurface");
			if (status)
			{
				_info.surface = surface;
				status = selectDevice(request, diagnostics);
			}
		}
		if (!status)
			destroy();
		return status;
	}

	bool VulkanDeviceContext::waitForShutdown(Result<>& status, std::string_view sample)
	{
		if (!_info.device)
			return false;

		if (!status)
			_fault.capture(status.error().result, status.error().message, sample, _info.properties, _faultDirectory);

		const auto idle = vkDeviceWaitIdle(_info.device);
		if (idle != VK_SUCCESS && !_fault.lost())
		{
			_fault.capture(idle, "vkDeviceWaitIdle (shutdown)", sample, _info.properties, _faultDirectory);
			if (status || idle == VK_ERROR_DEVICE_LOST)
				status = checkResult(idle, "vkDeviceWaitIdle (shutdown)");
		}
		return idle == VK_SUCCESS && !_fault.lost();
	}

	void VulkanDeviceContext::destroy()
	{
		if (_info.device)
			vkDestroyDevice(_info.device, _info.allocator);
		if (_info.surface)
			vkDestroySurfaceKHR(_info.instance, _info.surface, _info.allocator);
		if (_debugMessenger)
			DestroyDebugMessenger(_info.instance, _debugMessenger, _info.allocator);
		if (_info.instance)
			vkDestroyInstance(_info.instance, _info.allocator);

		_info = {};
		_debugMessenger = {};
		_fault = {};
		_faultDirectory.clear();
	}

	Result<> VulkanDeviceContext::createInstance(const Window& window, uint32_t apiVersion)
	{
#if EUGENIX_DEBUG
		constexpr bool enableValidationLayers = true;
#else
		constexpr bool enableValidationLayers = false;
#endif
		if (!checkInstanceVersion(apiVersion))
			return fail(ErrorKind::Unsupported, "Vulkan instance API version unavailable");

		// Check both GLFW requirements and optional features against the same snapshot.
		uint32_t extensionPropertyCount{};
		EX_TRY(checkResult(vkEnumerateInstanceExtensionProperties(nullptr, &extensionPropertyCount, nullptr), "vkEnumerateInstanceExtensionProperties"));
		std::vector<VkExtensionProperties> extensionProperties(extensionPropertyCount);
		EX_TRY(checkResult(vkEnumerateInstanceExtensionProperties(nullptr, &extensionPropertyCount, extensionProperties.data()), "vkEnumerateInstanceExtensionProperties"));
		extensionProperties.resize(extensionPropertyCount);

		const auto extensionSupported = [&](std::string_view name)
		{
			return supportsExtension(extensionProperties, name);
		};
		auto instanceExtensions = window.RequiredExtensions();
		if (instanceExtensions.empty())
			return fail(ErrorKind::Initialization, "GLFW did not provide Vulkan surface extensions");
		for (const char* name : instanceExtensions)
		{
			if (!extensionSupported(name))
			{
				LogError("Required Vulkan instance extension '{}' is not supported.", name);
				return fail(ErrorKind::Unsupported, "Missing Vulkan instance extension");
			}
		}

		uint32_t layerPropertyCount{};
		EX_TRY(checkResult(vkEnumerateInstanceLayerProperties(&layerPropertyCount, nullptr), "vkEnumerateInstanceLayerProperties"));
		std::vector<VkLayerProperties> layerProperties(layerPropertyCount);
		EX_TRY(checkResult(vkEnumerateInstanceLayerProperties(&layerPropertyCount, layerProperties.data()), "vkEnumerateInstanceLayerProperties"));
		layerProperties.resize(layerPropertyCount);

#ifdef EUGENIX_VULKAN_INFO_OUTPUT
		LogInfo("Instance layers:");
		for (uint32_t i = 0; i < layerPropertyCount; ++i)
		{
			LogInfo("\t\t{} - {}", layerProperties[i].layerName, layerProperties[i].description);
		}

		LogInfo("Instance extensions:");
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
			.apiVersion = apiVersion
		};

		// Capture tools use object names and command regions in Release builds too.
		_info.debugUtils = extensionSupported(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
		if (_info.debugUtils)
			instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
		else if (enableValidationLayers)
			LogWarn("VK_EXT_debug_utils extension not available");

		if (extensionSupported(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
		{
			instanceExtensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
			_info.properties2KHR = apiVersion < VK_API_VERSION_1_1;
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

		_info.validation = !instanceLayers.empty();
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
		if (enableValidationLayers && _info.debugUtils)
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

		VkInstance instance{};
		EX_TRY(checkResult(vkCreateInstance(&instanceInfo, _info.allocator, &instance), "vkCreateInstance"));
		_info.instance = instance;

		if (enableValidationLayers && _info.debugUtils)
		{
			VkDebugUtilsMessengerEXT messenger{};
			if (CreateDebugMessenger(instance, &debugInfo, _info.allocator, &messenger) == VK_SUCCESS)
				_debugMessenger = messenger;
			else
				LogWarn("Failed to create debug messenger");
		}

		return {};
	}

	Result<> VulkanDeviceContext::selectDevice(const VulkanConfig& request, DeviceDiagnostics diagnostics)
	{
		uint32_t count{};
		EX_TRY(checkResult(vkEnumeratePhysicalDevices(_info.instance, &count, nullptr), "vkEnumeratePhysicalDevices"));
		if (!count)
			return fail(ErrorKind::Unsupported, "No Vulkan physical devices");

		std::vector<VkPhysicalDevice> devices(count);
		EX_TRY(checkResult(vkEnumeratePhysicalDevices(_info.instance, &count, devices.data()), "vkEnumeratePhysicalDevices"));
		std::vector<VulkanDeviceInfo> candidates(count, _info);
		for (uint32_t i = 0; i < count; ++i)
		{
			candidates[i].physicalDevice = devices[i];
			vkGetPhysicalDeviceProperties(devices[i], &candidates[i].properties);
		}
		std::stable_partition(candidates.begin(), candidates.end(), [](const auto& candidate)
		{
			return candidate.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
		});

		for (auto& candidate : candidates)
		{
			const auto device = candidate.physicalDevice;
			if (candidate.properties.apiVersion < request.apiVersion)
				continue;

			auto families = findQueueFamilies(device, candidate.surface, candidate.queues);
			if (!families.IsComplete())
				continue;

			uint32_t extensionCount{};
			if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr) != VK_SUCCESS)
				continue;

			auto& extensions = candidate.extensions;
			extensions.resize(extensionCount);
			if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, extensions.data()) != VK_SUCCESS)
				continue;
			extensions.resize(extensionCount);
			if (!supportsExtension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
				continue;

			VkSurfaceCapabilitiesKHR caps{};
			const auto usage = request.forcedImageUsage.value_or(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
			if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, candidate.surface, &caps) != VK_SUCCESS ||
				(caps.supportedUsageFlags & usage) != usage)
				continue;

			// Optional features negotiated on one adapter must not affect the next candidate.
			auto& config = candidate.enabled;
			config = request;
			if (config.optionalMultiDrawIndirect || config.optionalIndirectFirstInstance ||
				config.optionalTextureCompressionBC || config.optionalSamplerAnisotropy)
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
					config.features.multiDrawIndirect = supported.multiDrawIndirect;
				if (config.optionalIndirectFirstInstance || (config.optionalMultiDrawIndirect && config.descriptorIndexing))
					config.features.drawIndirectFirstInstance = supported.drawIndirectFirstInstance;
			}
			config.meshShader = config.meshShader && config.apiVersion >= VK_API_VERSION_1_2 &&
				supportsExtension(extensions, VK_EXT_MESH_SHADER_EXTENSION_NAME);
			config.taskShader = config.meshShader && config.taskShader;
			config.meshShaderQueries = config.meshShader && config.meshShaderQueries;
			config.meshShaderNarrowStorage = config.meshShader && config.meshShaderNarrowStorage;
			config.rayQuery = config.rayQuery && config.apiVersion >= VK_API_VERSION_1_2 &&
				supportsExtension(extensions, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
				supportsExtension(extensions, VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
				supportsExtension(extensions, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
			config.clusterAcceleration = config.clusterAcceleration && config.rayQuery &&
				supportsExtension(extensions, VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME);
			config.opacityMicromap = config.opacityMicromap && config.rayQuery &&
				config.apiVersion >= VK_API_VERSION_1_3 && config.synchronization2 &&
				supportsExtension(extensions, VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
#ifdef VK_EXT_descriptor_heap
			config.descriptorHeap = config.descriptorHeap && config.apiVersion >= VK_API_VERSION_1_3 &&
				supportsExtension(extensions, VK_KHR_MAINTENANCE_5_EXTENSION_NAME) &&
				supportsExtension(extensions, VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
#else
			config.descriptorHeap = false;
#endif
			config.pipelineFeedback = config.apiVersion >= VK_API_VERSION_1_3 ||
				supportsExtension(extensions, VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME);
			config.memoryBudget = config.memoryBudget &&
				supportsExtension(extensions, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
			candidate.graphicsFamily = *families.graphics;
			candidate.presentFamily = *families.present;
			if (!createDevice(candidate, diagnostics))
				continue;

			vkGetPhysicalDeviceMemoryProperties(device, &candidate.memory);
			_info = std::move(candidate);
			const auto& properties = _info.properties;
			LogInfo("GPU: {} (Vulkan {}.{}.{})", properties.deviceName, VK_API_VERSION_MAJOR(properties.apiVersion),
				VK_API_VERSION_MINOR(properties.apiVersion), VK_API_VERSION_PATCH(properties.apiVersion));
			return {};
		}

		return fail(ErrorKind::Unsupported, "No compatible Vulkan device supports the requested configuration and presentation.");
	}

	bool VulkanDeviceContext::createDevice(VulkanDeviceInfo& candidate, DeviceDiagnostics diagnostics)
	{
		auto& config = candidate.enabled;
		const auto& extensions = candidate.extensions;
		std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
		std::set<uint32_t> uniqueQueueFamilies = { candidate.graphicsFamily, candidate.presentFamily };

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
			vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);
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
			vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);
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
			vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);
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
			vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);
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
			if (config.fp16VectorWidth && supportsExtension(extensions, VK_NV_COOPERATIVE_VECTOR_EXTENSION_NAME))
				support.pNext = &vectors;
			vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);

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
				supportsFp16Product(candidate.instance, candidate.physicalDevice, config.fp16VectorWidth, config.fp16VectorStage))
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
		const bool canQuery = config.apiVersion >= VK_API_VERSION_1_1 || candidate.properties2KHR;
		if (diagnostics != DeviceDiagnostics::Off && canQuery && supportsExtension(extensions, VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
		{
			VkPhysicalDeviceFeatures2 available{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
			available.pNext = &fault;
			if (candidate.properties2KHR)
			{
				auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2KHR>(
					vkGetInstanceProcAddr(candidate.instance, "vkGetPhysicalDeviceFeatures2KHR"));
				if (query)
					query(candidate.physicalDevice, &available);
			}
			else
				vkGetPhysicalDeviceFeatures2(candidate.physicalDevice, &available);

			if (fault.deviceFault)
			{
				deviceExtensions.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
				chain(&fault);
			}
		}
		bool checkpoints = diagnostics == DeviceDiagnostics::Checkpoints && canQuery &&
			supportsExtension(extensions, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME);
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
		auto result = vkCreateDevice(candidate.physicalDevice, &createInfo, candidate.allocator, &device);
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
			result = vkCreateDevice(candidate.physicalDevice, &createInfo, candidate.allocator, &device);
		}
		if (result != VK_SUCCESS)
		{
			LogWarn("vkCreateDevice failed on {} with VkResult {}", candidate.properties.deviceName, int(result));
			return false;
		}
		// Names are Vulkan string literals. A diagnostics retry may have shortened this list.
		candidate.enabledExtensions.assign(deviceExtensions.begin(), deviceExtensions.begin() + createInfo.enabledExtensionCount);
		candidate.device = device;
		config.features = deviceFeatures.features;

		vkGetDeviceQueue(candidate.device, candidate.graphicsFamily, 0, &candidate.graphicsQueue);
		vkGetDeviceQueue(candidate.device, candidate.presentFamily, 0, &candidate.presentQueue);

		DeviceFault::Functions api;
		if (fault.deviceFault)
			api.query = reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(vkGetDeviceProcAddr(candidate.device, "vkGetDeviceFaultInfoEXT"));
		if (checkpoints)
		{
			api.mark = reinterpret_cast<PFN_vkCmdSetCheckpointNV>(vkGetDeviceProcAddr(candidate.device, "vkCmdSetCheckpointNV"));
			api.checkpoints = reinterpret_cast<PFN_vkGetQueueCheckpointDataNV>(
				vkGetDeviceProcAddr(candidate.device, "vkGetQueueCheckpointDataNV"));
			if (!api.mark || !api.checkpoints)
			{
				api.mark = nullptr;
				api.checkpoints = nullptr;
			}
		}
		_fault.attach(candidate.device, candidate.graphicsQueue, api, api.query && fault.deviceFaultVendorBinary);

		return true;
	}
} // namespace Eugenix::Vulkan
