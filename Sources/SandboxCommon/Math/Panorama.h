#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Eugenix::Sandbox::Panorama
{
    inline glm::vec2 LongitudeLatitude(const glm::vec3& direction)
    {
        return {std::atan2(direction.z, direction.x), std::asin(std::clamp(direction.y, -1.0f, 1.0f))};
    }

    inline glm::vec3 Direction(float longitude, float latitude)
    {
        return {std::cos(latitude) * std::cos(longitude), std::sin(latitude),
                std::cos(latitude) * std::sin(longitude)};
    }

    // OGLDev 56 uses tightly packed RGBA8 rows. Wrap at the seam and clamp at the poles.
    inline glm::vec3 Sample(const uint8_t* pixels, int width, int height, const glm::vec3& direction)
    {
        const auto angles = LongitudeLatitude(direction);
        const float u = angles.x / glm::two_pi<float>() + 0.5f;
        const float v = angles.y / glm::pi<float>() + 0.5f;
        const float x = u * width - 0.5f;
        const float y = v * height - 0.5f;
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const float fx = x - std::floor(x);
        const float fy = y - std::floor(y);

        const auto texel = [&](int px, int py)
        {
            px = (px % width + width) % width;
            py = std::clamp(py, 0, height - 1);
            const auto* pixel = pixels + (py * width + px) * 4;
            return glm::vec3(pixel[0], pixel[1], pixel[2]) / 255.0f;
        };

        const auto bottom = glm::mix(texel(x0, y0), texel(x0 + 1, y0), fx);
        const auto top = glm::mix(texel(x0, y0 + 1), texel(x0 + 1, y0 + 1), fx);
        return glm::mix(bottom, top, fy);
    }
} // namespace Eugenix::Sandbox::Panorama
