#pragma once

#include "Vulkan.h"

namespace Eugenix::Vulkan
{
	class Context final
	{
	public:
		bool Init(/*Config*/)
		{
			//m_createInfo = createInfo;
			//VK_CHECK_FALSE(volkInitialize());

			if (!initInstance()) return false;
			if (!selectPhysicalDevice()) return false;
			if (!initLogicalDevice()) return false;

			return true;
		}

		void Cleanup()
		{
			if (_device) vkDeviceWaitIdle(_device);
			if (_instance /* && m_createInfo.enableValidationLayers */ && vkDestroyDebugUtilsMessengerEXT)
				vkDestroyDebugUtilsMessengerEXT(_instance, m_callback, nullptr);

			if (_device) vkDestroyDevice(_device, nullptr);
			if (_instance) vkDestroyInstance(_instance, nullptr);
		}

		VkDevice         GetDevice() const { return _device; }
		VkPhysicalDevice GetPhysicalDevice() const { return _physicalDevice; }
		VkInstance       GetInstance() const { return _instance; }

	private:
		static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* callbackData, void*);

		bool initInstance();
		bool selectPhysicalDevice();
		//QueueInfo getQueue(VkQueueFlagBits flags) const;
		bool initLogicalDevice();

		VkInstance _instance{ VK_NULL_HANDLE };

		VkPhysicalDevice _physicalDevice{ VK_NULL_HANDLE };

		VkDevice _device{ VK_NULL_HANDLE };

		VkDebugUtilsMessengerEXT           m_callback{ VK_NULL_HANDLE };  // The debug callback

		// Core features
		VkPhysicalDeviceFeatures2        m_deviceFeatures{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		VkPhysicalDeviceVulkan11Features m_features11{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
		VkPhysicalDeviceVulkan12Features m_features12{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		VkPhysicalDeviceVulkan13Features m_features13{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		VkPhysicalDeviceVulkan14Features m_features14{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES };
	};
} // namespace Eugenix::Vulkan
