#pragma once

#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    enum class BarrierMode
    {
        Core,
        Synchronization2,
        // Opt in only for images sampled in fragment/compute and used as storage in compute.
        FragmentCompute
    };

    struct ImageScope
    {
        VkPipelineStageFlags2 stages{};
        VkAccessFlags2 access{};

        static constexpr ImageScope fragmentCompute(VkImageLayout layout)
        {
            switch (layout)
            {
                case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
                    return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
                case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
                    return {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
                case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
                    return {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
                case VK_IMAGE_LAYOUT_GENERAL:
                    // The depth pyramid also samples the previous mip while writing the next.
                    return {VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT |
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
                case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
                    return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
                case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
                    return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
                default:
                    return {};
            }
        }

        static constexpr void apply(VkImageMemoryBarrier2& b, BarrierMode mode)
        {
            const bool initial = b.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED;
            if (mode == BarrierMode::FragmentCompute)
            {
                const auto src = fragmentCompute(b.oldLayout);
                const auto dst = fragmentCompute(b.newLayout);
                if ((initial || src.stages) && dst.stages)
                {
                    b.srcStageMask = src.stages;
                    b.srcAccessMask = src.access;
                    b.dstStageMask = dst.stages;
                    b.dstAccessMask = dst.access;
                    return;
                }
            }

            // Preserve the original synchronization2 path for other samples and unknown layouts.
            b.srcStageMask = initial ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.srcAccessMask = initial ? 0 : VK_ACCESS_2_MEMORY_WRITE_BIT;
            b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        }
    };
} // namespace Eugenix::Vulkan
