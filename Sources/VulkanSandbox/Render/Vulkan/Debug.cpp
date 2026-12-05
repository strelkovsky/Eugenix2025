#include "Debug.h"

#include "Engine/CompileConfig.h"
#include "Engine/Core/Log.h"

namespace
{
    const char* severity_to_str(VkDebugUtilsMessageSeverityFlagBitsEXT severity)
    {
        switch (severity)
        {
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT: return "VERBOSE";
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:    return "INFO";
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT: return "WARNING";
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:   return "ERROR";
        default: return "UNKNOWN";
        }
    }

    const char* type_to_str(VkDebugUtilsMessageTypeFlagsEXT type)
    {
        if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)     return "VALIDATION";
        if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)    return "PERFORMANCE";
        if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT)        return "GENERAL";
        return "UNKNOWN";
    }

    VKAPI_ATTR VkBool32 VKAPI_CALL debug_utils_callback(
        VkDebugUtilsMessageSeverityFlagBitsEXT       messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT              messageTypes,
        const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
        void*                                        /*pUserData*/)
    {
        // TODO : add filter by messageSeverity
        switch (messageSeverity)
        {
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT:
            Eugenix::LogVerbose("[Vulkan] {} {} {}", severity_to_str(messageSeverity), type_to_str(messageTypes),
                pCallbackData && pCallbackData->pMessage ? pCallbackData->pMessage : "(no message)");
            break;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:   
            Eugenix::LogInfo("[Vulkan] {} {} {}", severity_to_str(messageSeverity), type_to_str(messageTypes),
                pCallbackData && pCallbackData->pMessage ? pCallbackData->pMessage : "(no message)");
            break;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT: 
            Eugenix::LogWarn("[Vulkan] {} {} {}", severity_to_str(messageSeverity), type_to_str(messageTypes),
                pCallbackData && pCallbackData->pMessage ? pCallbackData->pMessage : "(no message)");
            break;
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:   
            Eugenix::LogError("[Vulkan] {} {} {}", severity_to_str(messageSeverity), type_to_str(messageTypes),
                pCallbackData && pCallbackData->pMessage ? pCallbackData->pMessage : "(no message)");
            break;
        }

        return VK_FALSE;
    }
}

namespace Eugenix::Vulkan
{
    VkDebugUtilsMessengerCreateInfoEXT CreateDebugMessengerInfo()
    {
        VkDebugUtilsMessengerCreateInfoEXT info{};
        info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;

        info.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;

        info.messageType =
            VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

        info.pfnUserCallback = debug_utils_callback;

        return info;
    }

    VkResult CreateDebugMessenger(
        VkInstance instance,
        const VkDebugUtilsMessengerCreateInfoEXT* createInfo,
        const VkAllocationCallbacks* allocator,
        VkDebugUtilsMessengerEXT* messenger)
    {
        auto func =
            (PFN_vkCreateDebugUtilsMessengerEXT)
            vkGetInstanceProcAddr(
                instance,
                "vkCreateDebugUtilsMessengerEXT");

        if (func != nullptr)
        {
            return func(instance, createInfo, allocator, messenger);
        }

        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }

    void DestroyDebugMessenger(
        VkInstance instance,
        VkDebugUtilsMessengerEXT messenger,
        const VkAllocationCallbacks* allocator)
    {
        auto func = 
            (PFN_vkDestroyDebugUtilsMessengerEXT)
            vkGetInstanceProcAddr(
                instance,
                "vkDestroyDebugUtilsMessengerEXT");

        if (func != nullptr)
        {
            func(instance, messenger, allocator);
        }
    }
} // Eugenix::Vulkan