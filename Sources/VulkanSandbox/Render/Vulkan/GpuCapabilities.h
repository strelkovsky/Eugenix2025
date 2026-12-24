#pragma once

#include <algorithm>
#include <string_view>
#include <vector>
#include "CooperativeVector.h"
#include "Result.h"

namespace Eugenix::Vulkan
{
    // One snapshot of the physical adapter. No logical device features are enabled here.
    struct GpuCapabilities
    {
        VkPhysicalDeviceProperties properties{};
        VkPhysicalDeviceFeatures core{};
        VkPhysicalDeviceMemoryProperties memory{};
        VkSurfaceCapabilitiesKHR surface{};
        uint32_t loader = VK_API_VERSION_1_0;
        uint32_t graphics{}, present{};
        std::vector<VkQueueFamilyProperties> queues;
        std::vector<VkExtensionProperties> extensions;
        std::vector<VkPresentModeKHR> modes;
        std::string driver;
        bool extended{}, dynamicRendering{}, sync2{}, timeline{}, drawParameters{}, demote{};
        bool indirectCount{}, nonUniformImages{}, address{}, fp16{}, memoryModel{}, deviceScope{};
        bool mesh{}, task{}, meshQueries{}, narrowStorage{}, rayQuery{}, micromap{}, clusters{};
        bool descriptorHeap{}, deviceFault{}, cooperative{};
        VectorSupport vectors;

        bool has(std::string_view name) const
        {
            return std::ranges::any_of(extensions, [name](const auto& item) { return item.extensionName == name; });
        }

        bool compute() const
        {
            return graphics < queues.size() && (queues[graphics].queueFlags & VK_QUEUE_COMPUTE_BIT);
        }

        bool vectorProduct(uint32_t width, VkShaderStageFlagBits stage, bool requireDeviceScope) const
        {
            return cooperative && fp16 && memoryModel && (!requireDeviceScope || deviceScope) &&
                   vectors.supports(width, stage);
        }

        Result<> query(VkInstance instance, VkPhysicalDevice gpu, VkSurfaceKHR window, uint32_t graphicsFamily,
                       uint32_t presentFamily, bool properties2KHR)
        {
            *this = {};
            graphics = graphicsFamily;
            present = presentFamily;
            if (const auto version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
                    vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion")))
                EX_TRY(checkResult(version(&loader), "Inspector loader version"));

            vkGetPhysicalDeviceProperties(gpu, &properties);
            vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
            vkGetPhysicalDeviceFeatures(gpu, &core);
            uint32_t count{};
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
            queues.resize(count);
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
            queues.resize(count);

            EX_TRY(checkResult(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, window, &surface), "Inspector surface"));
            EX_TRY(checkResult(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, window, &count, nullptr), "Present modes"));
            modes.resize(count);
            EX_TRY(checkResult(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, window, &count, modes.data()), "Present modes"));
            modes.resize(count);
            EX_TRY(checkResult(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr), "GPU extensions"));
            extensions.resize(count);
            EX_TRY(checkResult(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, extensions.data()), "GPU extensions"));
            extensions.resize(count);
            std::ranges::sort(extensions, {}, [](const auto& ext) { return std::string_view(ext.extensionName); });

            // The browser keeps a Vulkan 1.0 instance even on devices running newer sample paths.
            if (!properties2KHR)
                return {};
            const auto getFeatures = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2KHR>(
                vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2KHR"));
            const auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2KHR>(
                vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2KHR"));
            if (!getFeatures || !getProperties)
                return {};
            extended = true;

            VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            auto chain = [&](auto& value)
            {
                value.pNext = features.pNext;
                features.pNext = &value;
            };

            VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
            VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
            VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceShaderDrawParametersFeatures draw{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES};
            VkPhysicalDeviceMeshShaderFeaturesEXT meshes{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT};
            VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
            VkPhysicalDeviceRayQueryFeaturesKHR rays{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
            VkPhysicalDeviceOpacityMicromapFeaturesEXT opacity{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT};
            VkPhysicalDeviceClusterAccelerationStructureFeaturesNV clas{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_FEATURES_NV};
            VkPhysicalDeviceFaultFeaturesEXT fault{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
            VkPhysicalDeviceCooperativeVectorFeaturesNV vector{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_VECTOR_FEATURES_NV};

            if (properties.apiVersion >= VK_API_VERSION_1_2)
            {
                chain(v11);
                chain(v12);
                VkPhysicalDeviceDriverProperties info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
                VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &info};
                getProperties(gpu, &props);
                driver = std::string(info.driverName) + "  " + info.driverInfo;
            }
            else if (properties.apiVersion >= VK_API_VERSION_1_1)
                chain(draw);
            if (properties.apiVersion >= VK_API_VERSION_1_3)
                chain(v13);
            if (has(VK_EXT_MESH_SHADER_EXTENSION_NAME))
                chain(meshes);
            if (has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && has(VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
                has(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME))
            {
                chain(acceleration);
                chain(rays);
                if (has(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME))
                    chain(opacity);
                if (has(VK_NV_CLUSTER_ACCELERATION_STRUCTURE_EXTENSION_NAME))
                    chain(clas);
            }
            if (has(VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
                chain(fault);
            if (has(VK_NV_COOPERATIVE_VECTOR_EXTENSION_NAME))
                chain(vector);
#ifdef VK_EXT_descriptor_heap
            VkPhysicalDeviceDescriptorHeapFeaturesEXT heaps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT};
            VkPhysicalDeviceMaintenance5FeaturesKHR maintenance{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR};
            if (has(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME) && has(VK_KHR_MAINTENANCE_5_EXTENSION_NAME))
            {
                chain(heaps);
                chain(maintenance);
            }
#endif
            getFeatures(gpu, &features);
            dynamicRendering = v13.dynamicRendering;
            sync2 = v13.synchronization2;
            demote = v13.shaderDemoteToHelperInvocation;
            timeline = v12.timelineSemaphore;
            indirectCount = v12.drawIndirectCount;
            drawParameters = v11.shaderDrawParameters || draw.shaderDrawParameters;
            nonUniformImages = v12.shaderSampledImageArrayNonUniformIndexing;
            address = v12.bufferDeviceAddress;
            fp16 = v12.shaderFloat16;
            memoryModel = v12.vulkanMemoryModel;
            deviceScope = v12.vulkanMemoryModelDeviceScope;
            mesh = meshes.meshShader;
            task = mesh && meshes.taskShader && core.vertexPipelineStoresAndAtomics;
            meshQueries = mesh && meshes.meshShaderQueries;
            narrowStorage = v11.storageBuffer16BitAccess && v12.storageBuffer8BitAccess;
            rayQuery = address && acceleration.accelerationStructure && rays.rayQuery;
            micromap = rayQuery && opacity.micromap;
            clusters = rayQuery && clas.clusterAccelerationStructure;
#ifdef VK_EXT_descriptor_heap
            descriptorHeap = heaps.descriptorHeap && maintenance.maintenance5 && address;
#endif
            deviceFault = fault.deviceFault;
            cooperative = vector.cooperativeVector;
            if (cooperative)
                vectors = queryVectorSupport(instance, gpu, getProperties);
            return {};
        }
    };
} // namespace Eugenix::Vulkan
