#pragma once

#include "Engine/Imaging/NormalMap.h"
#include <glm/gtc/constants.hpp>
#include <cmath>

namespace Eugenix::Sandbox::Patterns
{
    inline Imaging::ImageData DeferredChecker()
    {
        return Imaging::CreateCheckerboard<64, 8>({105, 105, 105, 255}, {215, 215, 215, 255});
    }

    inline Imaging::ImageData BreakoutSprite()
    {
        return Imaging::GenerateRgba8<8>([](int x, int y)
        {
            const uint8_t value = (x == 0 || y == 0 || x == 7 || y == 7) ? 190 : 255;
            return Imaging::Rgba8{value, value, value, 255};
        });
    }

    inline Imaging::ImageData TerrainHeight()
    {
        constexpr int size = 128;
        return Imaging::GenerateR8<size>([](int x, int y)
        {
            const float u = float(x) / (size - 1), v = float(y) / (size - 1);
            const auto hill = [=](float cx, float cy, float scale)
            {
                const float dx = u - cx, dy = v - cy;
                return std::exp(-(dx * dx + dy * dy) * scale);
            };
            return Imaging::Unorm8(0.65f * hill(0.34f, 0.45f, 28.0f) +
                                   0.45f * hill(0.72f, 0.68f, 45.0f) +
                                   0.16f * hill(0.58f, 0.23f, 75.0f));
        });
    }

    enum class NormalAlpha
    {
        Opaque,
        Depth
    };

    inline Imaging::ImageData SurfaceNormals(NormalAlpha mode)
    {
        const auto height = [](float u, float v)
        {
            constexpr float tau = 6.28318530718f;
            return 0.018f * (std::cos(tau * 4.0f * u) + std::cos(tau * 4.0f * v)) +
                   0.003f * std::sin(tau * 20.0f * u) * std::sin(tau * 16.0f * v);
        };
        return Imaging::CreateNormalMap<256>(height, [=](float u, float v) -> uint8_t
        {
            if (mode == NormalAlpha::Opaque)
                return 255;
            const float h = std::clamp((height(u, v) + 0.039f) / 0.078f, 0.0f, 1.0f);
            return static_cast<uint8_t>((1.0f - h) * 255.0f + 0.5f);
        });
    }

    inline Imaging::ImageData GammaFloor()
    {
        constexpr int size = 256;
        return Imaging::GenerateRgba8<size>([](int x, int y)
        {
            const float u = (float(x) + 0.5f) / size;
            const float v = (float(y) + 0.5f) / size;
            const float grain = 0.92f + 0.08f * std::sin(glm::two_pi<float>() *
                                                       (v * 14.0f + 0.12f * std::sin(u * 15.0f)));
            const bool seam = x < 3 || y < 3;
            const bool dark = ((x / 64) + (y / 64)) % 2 == 0;
            const float level = (seam ? 0.18f : (dark ? 0.46f : 0.72f)) * grain;
            return Imaging::Opaque({level, level * 0.82f, level * 0.64f});
        });
    }

    inline constexpr int BindlessCount = 4;

    inline Imaging::ImageData BindlessTile(int index)
    {
        if (index < 0 || index >= BindlessCount)
            return {};

        const std::array<glm::vec3, BindlessCount> palette = {{
            {0.95f, 0.28f, 0.22f}, {0.20f, 0.68f, 0.95f}, {0.30f, 0.83f, 0.40f}, {0.95f, 0.70f, 0.18f}
        }};
        return Imaging::GenerateRgba8<128>([&](int x, int y)
        {
            bool bright;
            switch (index)
            {
            case 0: bright = (x / 16 + y / 16) % 2 == 0; break;
            case 1: bright = (x / 12) % 2 == 0; break;
            case 2: bright = (y / 12) % 2 == 0; break;
            default: bright = ((x + y) / 16) % 2 == 0; break;
            }
            return Imaging::Opaque(palette[index] * (bright ? 1.0f : 0.30f));
        });
    }

    inline Imaging::ImageData Projector()
    {
        constexpr int size = 512;
        return Imaging::GenerateRgba8<size>([](int x, int y)
        {
            const float u = (float(x) + 0.5f) / size;
            const float v = (float(y) + 0.5f) / size;
            const float dx = u - 0.5f, dy = v - 0.5f;
            const float radius = std::sqrt(dx * dx + dy * dy);
            const bool grid = x % 64 < 3 || y % 64 < 3;
            const bool ring = std::abs(radius - 0.32f) < 0.012f || std::abs(radius - 0.17f) < 0.009f;
            const bool cross = (std::abs(dx) < 0.01f || std::abs(dy) < 0.01f) && radius < 0.39f;
            const float fade = std::clamp((0.49f - std::max(std::abs(dx), std::abs(dy))) * 25.0f, 0.0f, 1.0f);
            const float wave = 0.5f + 0.5f * std::cos(glm::two_pi<float>() * (u + v));
            glm::vec3 rgb(0.20f + 0.55f * u, 0.22f + 0.48f * v, 0.20f + 0.50f * wave);
            if (grid || ring || cross)
                rgb = glm::vec3(1.0f, 0.95f, 0.72f);
            return Imaging::Opaque(rgb * fade);
        });
    }
} // namespace Eugenix::Sandbox::Patterns
