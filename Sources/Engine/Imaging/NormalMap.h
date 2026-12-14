#pragma once

#include "ProceduralImage.h"

namespace Eugenix::Imaging
{
    // Sample the height function across the tile boundary to keep periodic normals continuous.
    template <int Size>
    ImageData CreateNormalMap(auto height, auto alpha)
    {
        return GenerateRgba8<Size>([&](int x, int y)
        {
            constexpr float step = 1.0f / Size;
            const float u = (float(x) + 0.5f) * step;
            const float v = (float(y) + 0.5f) * step;
            const float du = (height(u + step, v) - height(u - step, v)) / (2.0f * step);
            const float dv = (height(u, v + step) - height(u, v - step)) / (2.0f * step);
            const auto normal = glm::normalize(glm::vec3(-du, -dv, 1.0f));

            Rgba8 pixel{};
            for (int channel = 0; channel < 3; ++channel)
            {
                const float value = std::clamp(normal[channel] * 0.5f + 0.5f, 0.0f, 1.0f);
                pixel[channel] = static_cast<uint8_t>(value * 255.0f + 0.5f);
            }
            pixel[3] = alpha(u, v);
            return pixel;
        });
    }
} // namespace Eugenix::Imaging
