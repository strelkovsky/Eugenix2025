#pragma once

#include "ImageData.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cstddef>

namespace Eugenix::Imaging
{
    using Rgba8 = std::array<uint8_t, 4>;

    inline uint8_t Unorm8(float value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
    }

    inline Rgba8 Opaque(glm::vec3 color)
    {
        return {Unorm8(color.r), Unorm8(color.g), Unorm8(color.b), 255};
    }

    template <int Width, int Height = Width, int Layers = 1>
    ImageData GenerateRgba8(auto sample)
    {
        static_assert(Width > 0 && Height > 0);
        static_assert(Layers == 1 || (Layers == 6 && Width == Height));
        static_assert(Width <= SIZE_MAX / Height / 4 / Layers);
        ImageData image{Width, Height, 4, Layers, {}};
        image.pixels.resize(std::size_t(Width) * Height * 4 * Layers);
        auto* out = image.pixels.data();
        for (int layer = 0; layer < Layers; ++layer)
            for (int y = 0; y < Height; ++y)
                for (int x = 0; x < Width; ++x)
                {
                    Rgba8 pixel;
                    if constexpr (Layers == 1)
                        pixel = sample(x, y);
                    else
                        pixel = sample(layer, x, y);
                    out = std::copy(pixel.begin(), pixel.end(), out);
                }

        return image;
    }

    template <int Width, int Height = Width>
    ImageData GenerateR8(auto sample)
    {
        static_assert(Width > 0 && Height > 0);
        static_assert(Width <= SIZE_MAX / Height);
        ImageData image{Width, Height, 1, 1, {}};
        image.pixels.resize(std::size_t(Width) * Height);
        auto* out = image.pixels.data();
        for (int y = 0; y < Height; ++y)
            for (int x = 0; x < Width; ++x)
                *out++ = sample(x, y);

        return image;
    }

    template <int Size, int Cell>
    ImageData CreateCheckerboard(Rgba8 even, Rgba8 odd)
    {
        static_assert(Cell > 0);
        return GenerateRgba8<Size>([=](int x, int y)
        {
            return (x / Cell + y / Cell) % 2 == 0 ? even : odd;
        });
    }
} // namespace Eugenix::Imaging
