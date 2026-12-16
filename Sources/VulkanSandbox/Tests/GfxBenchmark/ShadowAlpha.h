#pragma once

#include <cstdint>
#include <span>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class ShadowAlpha
    {
        Alpha,
        Mixed,
        Opaque
    };

    constexpr const char* alphaName(ShadowAlpha mode)
    {
        switch (mode)
        {
        case ShadowAlpha::Mixed:
            return "mixed";
        case ShadowAlpha::Opaque:
            return "opaque";
        default:
            return "alpha";
        }
    }

    // BistroRay samples mip zero with a cutoff of .38. Require at least 128/255
    // everywhere so interpolation and rounding cannot change the alpha test.
    constexpr bool opaqueRgba(std::span<const uint8_t> pixels)
    {
        if (pixels.empty() || pixels.size() % 4)
            return false;
        for (size_t i = 3; i < pixels.size(); i += 4)
            if (pixels[i] < 128)
                return false;
        return true;
    }

    // BC7 interpolation stays between the endpoints. Only their high bits
    // matter here, including when rotation swaps alpha with R, G or B.
    constexpr bool opaqueBc7Block(const uint8_t* block)
    {
        if (block[0] & 15)
            return true; // Modes 0-3 have implicit alpha 1.

        const auto high = [block](unsigned bit) { return (block[bit / 8] >> (bit % 8)) & 1; };
        if (block[0] & 0x30)
        {
            // Modes 4 and 5 both have an eight-bit header including rotation.
            const bool mode4 = (block[0] & 16) != 0;
            const unsigned rotation = (block[0] >> (mode4 ? 5 : 6)) & 3;
            const unsigned rgbBits = mode4 ? 5 : 7;
            const unsigned bits = rotation ? rgbBits : rgbBits + 1;
            const unsigned start = 8 + (rotation ? rotation - 1 : 3) * 2 * rgbBits;
            return high(start + bits - 1) && high(start + 2 * bits - 1);
        }
        // Mode 6 stores two 7-bit alpha endpoints, mode 7 four 5-bit endpoints.
        // P-bits are appended at the low end and cannot affect these tests.
        if (block[0] & 64)
            return high(55) && high(62);
        return (block[0] & 128) && high(78) && high(83) && high(88) && high(93);
    }

    constexpr bool opaqueBc7(std::span<const uint8_t> blocks, uint32_t width, uint32_t height)
    {
        const auto count = ((uint64_t(width) + 3) / 4) * ((uint64_t(height) + 3) / 4);
        if (!count || count > blocks.size() / 16)
            return false;
        for (size_t i = 0; i < count; ++i)
            if (!opaqueBc7Block(blocks.data() + 16 * i))
                return false;
        return true;
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
