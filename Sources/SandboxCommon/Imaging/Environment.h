#pragma once

#include "Engine/Imaging/ProceduralImage.h"
#include "Engine/Math/Cubemap.h"
#include "SandboxCommon/Math/Panorama.h"

namespace Eugenix::Sandbox::Environment
{
    inline Imaging::ImageData ColorCube()
    {
        const std::array<glm::vec3, 6> colors = {{
            {235, 80, 65}, {60, 170, 230}, {100, 190, 250}, {120, 95, 65}, {230, 185, 55}, {110, 210, 120}
        }};
        return Imaging::GenerateRgba8<64, 64, 6>([&](int face, int x, int y)
        {
            const float shade = (x / 8 + y / 8) % 2 ? 1.0f : 0.45f;
            const auto rgb = colors[face] * shade;
            return Imaging::Rgba8{uint8_t(rgb.r), uint8_t(rgb.g), uint8_t(rgb.b), 255};
        });
    }

    inline Imaging::ImageData FresnelCube()
    {
        constexpr int size = 128;
        return Imaging::GenerateRgba8<size, size, 6>([](int face, int x, int y)
        {
            const auto direction = Math::Cubemap::TexelDirection(face, x, y, size);
            const auto angles = Panorama::LongitudeLatitude(direction);
            const float band = 0.35f + 0.65f * std::pow(0.5f + 0.5f * std::cos(angles.x * 8.0f), 5.0f);
            const float rings = 0.65f + 0.35f * std::pow(0.5f + 0.5f * std::cos(angles.y * 10.0f), 5.0f);
            const glm::vec3 gradient = glm::vec3(0.5f) + 0.5f * direction;
            const glm::vec3 tint = glm::vec3(0.22f, 0.25f, 0.35f) + gradient * 0.65f;
            return Imaging::Opaque(tint * band * rings);
        });
    }

    inline Imaging::ImageData SkyPanorama()
    {
        constexpr int width = 1024, height = 512;
        return Imaging::GenerateRgba8<width, height>([](int x, int y)
        {
            const float u = (float(x) + 0.5f) / width;
            const float v = (float(y) + 0.5f) / height;
            const float longitude = (u - 0.5f) * glm::two_pi<float>();
            const float latitude = (v - 0.5f) * glm::pi<float>();
            const float horizon = 0.48f + 0.035f * std::sin(longitude * 5.0f) +
                                  0.018f * std::sin(longitude * 11.0f + 0.4f);
            const float sky = std::clamp((v - horizon) * 4.0f, 0.0f, 1.0f);
            glm::vec3 color = v < horizon ? glm::vec3(0.15f, 0.27f, 0.18f)
                                          : glm::mix(glm::vec3(0.85f, 0.71f, 0.51f),
                                                     glm::vec3(0.15f, 0.39f, 0.70f), sky);
            const auto dir = Panorama::Direction(longitude, latitude);
            const float sun = std::pow(std::max(glm::dot(dir, glm::normalize(glm::vec3(0.5f, 0.42f, -0.75f))),
                                                0.0f), 400.0f);
            color = glm::mix(color, glm::vec3(1.0f, 0.96f, 0.78f), sun);
            const float marker = std::pow(std::max(std::cos(longitude * 6.0f), 0.0f), 60.0f);
            if (v > horizon && v < horizon + 0.12f)
                color = glm::mix(color, glm::vec3(0.92f, 0.20f, 0.12f), marker * 0.8f);
            return Imaging::Opaque(color);
        });
    }

    inline Imaging::ImageData SkyCube(const Imaging::ImageData& panorama)
    {
        if (!panorama.Valid() || panorama.channels != 4 || panorama.layers != 1)
            return {};

        constexpr int size = 256;
        return Imaging::GenerateRgba8<size, size, 6>([&](int face, int x, int y)
        {
            const auto direction = Math::Cubemap::TexelDirection(face, x, y, size);
            return Imaging::Opaque(Panorama::Sample(panorama.pixels.data(), panorama.width, panorama.height,
                                                    direction));
        });
    }
} // namespace Eugenix::Sandbox::Environment
