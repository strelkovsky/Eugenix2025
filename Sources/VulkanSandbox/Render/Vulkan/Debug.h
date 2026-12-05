#pragma once

#include "Vulkan.h"

namespace Eugenix::Vulkan
{
	VkDebugUtilsMessengerCreateInfoEXT CreateDebugMessengerInfo();

    VkResult CreateDebugMessenger(
        VkInstance instance,
        const VkDebugUtilsMessengerCreateInfoEXT* createInfo,
        const VkAllocationCallbacks* allocator,
        VkDebugUtilsMessengerEXT* messenger);

    void DestroyDebugMessenger(
        VkInstance instance,
        VkDebugUtilsMessengerEXT messenger,
        const VkAllocationCallbacks* allocator);
} // Eugenix::Vulkan