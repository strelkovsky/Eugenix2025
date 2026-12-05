#pragma once

#include <vulkan/vulkan.h>
#include <stdexcept>
#include <string>

#include "Core/Log.h"

#define EUGENIX_VULKAN_ALLOCATOR nullptr

#define VERIFYVULKANRESULT(VkFunction) do { const VkResult scopedResult = (VkFunction); if (scopedResult != VK_SUCCESS) throw std::runtime_error(std::string("Vulkan call failed: ") + #VkFunction + " (" + std::to_string(static_cast<int>(scopedResult)) + ")"); } while (false)