#pragma once

#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace Eugenix::Vulkan
{
    constexpr bool isBC5OrBC7(VkFormat format)
    {
        return format == VK_FORMAT_BC5_UNORM_BLOCK || format == VK_FORMAT_BC7_UNORM_BLOCK ||
               format == VK_FORMAT_BC7_SRGB_BLOCK;
    }

    // Tightly packed, mip-major BC5/BC7 data. The extent is in texels, offsets in bytes.
    struct BlockMipChain
    {
        std::array<VkBufferImageCopy, 32> copies{};
        VkDeviceSize bytes{};

        constexpr BlockMipChain(VkExtent2D extent, uint32_t levels, uint32_t layers = 1)
        {
            if (!extent.width || !extent.height || !layers || !levels ||
                levels > static_cast<uint32_t>(std::bit_width(std::max(extent.width, extent.height))))
                return;

            for (uint32_t mip = 0; mip < levels; ++mip)
            {
                auto& copy = copies[mip];
                copy.bufferOffset = bytes;
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, layers};
                copy.imageExtent = {extent.width, extent.height, 1};
                const auto blocksX = (VkDeviceSize(extent.width) + 3) / 4;
                const auto blocksY = (VkDeviceSize(extent.height) + 3) / 4;
                bytes += blocksX * blocksY * 16 * layers;
                extent = {std::max(1u, extent.width / 2), std::max(1u, extent.height / 2)};
            }
        }
    };
} // namespace Eugenix::Vulkan
