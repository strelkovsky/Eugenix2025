#pragma once

#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // Borrowed for one recording. The frame slot and acquired image are independent indices.
    struct FrameContext
    {
        VkCommandBuffer commands{};
        uint32_t slot{};
        uint32_t imageIndex{};
        uint64_t serial{}; // Reserved at begin, committed only by a successful graphics submit.
    };
} // namespace Eugenix::Vulkan
