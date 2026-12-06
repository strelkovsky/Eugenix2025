#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <stdexcept>

#include <glm/vec3.hpp>

#include "Assets/Image.h"

namespace Eugenix::Tutorial
{
    using Rgba8 = std::array<std::uint8_t, 4>;

    inline Rgba8 OpaqueRgb8(glm::vec3 color)
    {
        const auto channel = [](float value) {
            return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
        };
        return { channel(color.r), channel(color.g), channel(color.b), 255 };
    }

    template<class SamplePixel>
    Assets::ImageData MakeRgbaImage(int width, int height, SamplePixel sample)
    {
        if (width <= 0 || height <= 0)
        {
            throw std::invalid_argument("Image dimensions must be positive");
        }
        auto image = Assets::MakeEmptyImage(width, height, 4);
        if (!image.pixels)
        {
            throw std::bad_alloc();
        }
        auto* destination = image.pixels.get();
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const Rgba8 pixel = sample(x, y);
                destination = std::copy(pixel.begin(), pixel.end(), destination);
            }
        }
        return image;
    }

    inline Assets::ImageData MakeCheckerImage(int size, int cellSize, Rgba8 even, Rgba8 odd)
    {
        if (cellSize <= 0)
        {
            throw std::invalid_argument("Checker cell size must be positive");
        }
        return MakeRgbaImage(size, size, [=](int x, int y) {
            return ((x / cellSize) % 2 == (y / cellSize) % 2) ? even : odd;
        });
    }
}
