#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Eugenix::Imaging
{
    // Tightly packed rows, then layers. The uploader selects the color space.
    struct ImageData
    {
        int width{}, height{}, channels{}, layers{1};
        std::vector<uint8_t> pixels;

        bool Valid() const
        {
            return width > 0 && height > 0 && (channels == 1 || channels == 4) &&
                   (layers == 1 || (layers == 6 && width == height)) &&
                   std::size_t(width) <= SIZE_MAX / height / channels / layers &&
                   pixels.size() == std::size_t(width) * height * channels * layers;
        }
    };
} // namespace Eugenix::Imaging
