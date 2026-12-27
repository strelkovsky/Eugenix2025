#pragma once

#include <array>

namespace Eugenix::Vulkan::Tutorial
{
    // Centred Halton (2,3) cycle in pixel units. Use the exact centre on a camera cut.
    constexpr std::array<float, 2> taaJitter(unsigned frame, bool upscale = false)
    {
        if (!frame)
            return {};
        if (upscale)
        {
            // Twice as many phases for the larger input pixel footprint.
            constexpr float x[] = {16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30, 1};
            constexpr float y[] = {9, 18, 3, 12, 21, 6, 15, 24, 1, 10, 19, 4, 13, 22, 7, 16};
            const auto i = (frame - 1) % std::size(x);
            return {(x[i] - 15.0625f) / 32.f, (y[i] - 12.5f) / 27.f};
        }
        constexpr float x[] = { .5f, .25f, .75f, .125f, .625f, .375f, .875f, .0625f };
        constexpr float y[] = { 3, 6, 1, 4, 7, 2, 5, 8 };
        const auto i = (frame - 1) % std::size(x);
        return {x[i] - .4453125f, y[i] / 9.f - .5f};
    }
}
