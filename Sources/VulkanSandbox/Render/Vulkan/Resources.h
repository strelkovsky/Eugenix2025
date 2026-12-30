#pragma once

#include "Result.h"

namespace Eugenix::Vulkan
{
    // The image owner also owns its views and must release them before the image.
    [[nodiscard]] inline Result<VkImageView> CreateImageView(VkDevice device, const VkAllocationCallbacks* allocator,
                                                             const VkImageViewCreateInfo& info)
    {
        VkImageView view{};
        EX_TRY(checkResult(vkCreateImageView(device, &info, allocator, &view), "vkCreateImageView"));
        return view;
    }
} // namespace Eugenix::Vulkan
