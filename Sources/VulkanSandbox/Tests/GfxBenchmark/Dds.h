#pragma once

#include "Render/Vulkan/BlockCompression.h"
#include <filesystem>
#include <fstream>
#include <vector>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // Only the three DX10 formats written by CompressTextures.py.
    constexpr uint32_t dxgiFormat(VkFormat format)
    {
        switch (format)
        {
        case VK_FORMAT_BC5_UNORM_BLOCK:
            return 83;
        case VK_FORMAT_BC7_UNORM_BLOCK:
            return 98;
        case VK_FORMAT_BC7_SRGB_BLOCK:
            return 99;
        default:
            return 0;
        }
    }

    struct DdsImage
    {
        using Header = std::array<uint32_t, 37>; // magic, DDS_HEADER, DDS_HEADER_DXT10
        VkExtent2D extent{};
        uint32_t levels{};
        std::vector<uint8_t> blocks;

        static constexpr bool valid(const Header& h, VkFormat format, uint64_t fileSize, uint32_t limit)
        {
            if (h[0] != 0x20534444 || h[1] != 124 || h[19] != 32 || !(h[20] & 4) || h[21] != 0x30315844)
                return false;
            // Accept a single 2D image, never a cube, array, volume or premultiplied surface.
            if (!isBC5OrBC7(format) || h[32] != dxgiFormat(format) || h[33] != 3 || h[34] != 0 ||
                h[35] != 1 || (h[36] & 7) == 2 || h[28] != 0 || h[6] > 1)
                return false;
            const VkExtent2D size{h[4], h[3]};
            const auto largest = std::max(size.width, size.height);
            if (!size.width || !size.height || largest > limit || h[7] != std::bit_width(largest))
                return false;
            return fileSize == sizeof(Header) + BlockMipChain(size, h[7]).bytes;
        }

        bool load(const std::filesystem::path& path, VkFormat format, uint32_t limit)
        {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file)
                return false;
            const auto size = file.tellg();
            Header h{};
            if (size < std::streamoff(sizeof(h)) || !file.seekg(0) ||
                !file.read(reinterpret_cast<char*>(h.data()), sizeof(h)) ||
                !valid(h, format, uint64_t(size), limit))
                return false;

            extent = {h[4], h[3]};
            levels = h[7];
            blocks.resize(size_t(size) - sizeof(h));
            return bool(file.read(reinterpret_cast<char*>(blocks.data()), std::streamsize(blocks.size())));
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
