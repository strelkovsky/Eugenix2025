#pragma once

#include <cmath>

#include <glad/glad.h>
#include <glm/geometric.hpp>

#include "ProceduralImage.h"
#include "Render/OpenGL/Texture2D.h"

namespace Eugenix::Tutorial
{
    enum class NormalMapAlpha { Opaque, Depth };

    inline void CreateSurfaceNormalMap(Render::OpenGL::Texture2D& texture, NormalMapAlpha alpha)
    {
        constexpr int size = 256;
        constexpr float step = 1.0f / size;
        const auto height = [](float u, float v) {
            constexpr float tau = 6.28318530718f;
            return 0.018f * (std::cos(tau * 4.0f * u) + std::cos(tau * 4.0f * v))
                + 0.003f * std::sin(tau * 20.0f * u) * std::sin(tau * 16.0f * v);
        };
        const auto image = MakeRgbaImage(size, size, [&](int x, int y) {
            const float u = (float(x) + 0.5f) * step;
            const float v = (float(y) + 0.5f) * step;
            const float du = (height(u + step, v) - height(u - step, v)) / (2.0f * step);
            const float dv = (height(u, v + step) - height(u, v - step)) / (2.0f * step);
            const auto normal = glm::normalize(glm::vec3(-du, -dv, 1.0f));
            Rgba8 pixel{ 0, 0, 0, 255 };
            for (int channel = 0; channel < 3; ++channel)
            {
                const float value = std::clamp(normal[channel] * 0.5f + 0.5f, 0.0f, 1.0f);
                pixel[channel] = static_cast<std::uint8_t>(value * 255.0f + 0.5f);
            }
            if (alpha == NormalMapAlpha::Depth)
            {
                // Zero depth is closest to the viewer.
                const float normalizedHeight = std::clamp((height(u, v) + 0.039f) / 0.078f, 0.0f, 1.0f);
                pixel[3] = static_cast<std::uint8_t>((1.0f - normalizedHeight) * 255.0f + 0.5f);
            }
            return pixel;
        });
        texture.Create();
        texture.Upload(image, { .colorSpace = Render::TextureColorSpace::Linear });
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
}
