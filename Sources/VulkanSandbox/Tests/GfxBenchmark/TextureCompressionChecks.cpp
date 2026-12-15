#include "Dds.h"

using namespace Eugenix::Vulkan;
using Tutorial::Bistro::DdsImage;

constexpr bool checkCopies()
{
    constexpr BlockMipChain chain({7, 5}, 3);
    const auto& copies = chain.copies;
    return chain.bytes == 96 && copies[0].bufferOffset == 0 && copies[1].bufferOffset == 64 &&
           copies[1].imageExtent.width == 3 && copies[1].imageExtent.height == 2 &&
           copies[2].bufferOffset == 80 && copies[2].imageSubresource.mipLevel == 2 &&
           copies[2].imageExtent.width == 1 && copies[2].imageExtent.height == 1 &&
           BlockMipChain({1, 1}, 1).bytes == 16 && BlockMipChain({2048, 2048}, 12).bytes == 5592432 &&
           BlockMipChain({0, 1}, 1).bytes == 0 && BlockMipChain({2, 2}, 3).bytes == 0;
}

constexpr bool checkHeader()
{
    DdsImage::Header h{};
    h[0] = 0x20534444;
    h[1] = 124;
    h[3] = 5;
    h[4] = 7;
    h[7] = 3;
    h[19] = 32;
    h[20] = 4;
    h[21] = 0x30315844;
    h[32] = 99;
    h[33] = 3;
    h[35] = 1;

    constexpr auto srgb = VK_FORMAT_BC7_SRGB_BLOCK;
    constexpr auto bytes = 148 + 96;
    if (!DdsImage::valid(h, srgb, bytes, 7) || DdsImage::valid(h, srgb, bytes - 1, 7) ||
        DdsImage::valid(h, srgb, bytes + 1, 7) || DdsImage::valid(h, srgb, bytes, 6) ||
        DdsImage::valid(h, VK_FORMAT_BC7_UNORM_BLOCK, bytes, 7) ||
        DdsImage::valid(h, VK_FORMAT_BC5_UNORM_BLOCK, bytes, 7))
        return false;
    for (auto index : {0, 1, 7, 19, 20, 21, 33, 35})
    {
        auto invalid = h;
        invalid[index] = 0;
        if (DdsImage::valid(invalid, srgb, bytes, 7))
            return false;
    }
    for (auto index : {28, 34, 35, 36})
    {
        auto invalid = h;
        invalid[index] = 2;
        if (DdsImage::valid(invalid, srgb, bytes, 7))
            return false;
    }
    h[7] = 2;
    if (DdsImage::valid(h, srgb, bytes - 16, 7))
        return false;
    h[3] = h[4] = h[7] = 1;
    h[32] = 83;
    return DdsImage::valid(h, VK_FORMAT_BC5_UNORM_BLOCK, 148 + 16, 1);
}

int main()
{
    static_assert(checkCopies());
    static_assert(checkHeader());
}
