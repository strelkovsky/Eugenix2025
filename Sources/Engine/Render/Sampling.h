#pragma once

#include "Engine/Imaging/ProceduralImage.h"
#include <glm/gtc/constants.hpp>
#include <cmath>
#include <random>

namespace Eugenix::Sampling
{
    // vec4 keeps the 16-byte stride used by arrays in the Vulkan uniform blocks.
    template <std::size_t Count>
    using SSAOKernel = std::array<glm::vec4, Count>;

    template <std::size_t Count>
    SSAOKernel<Count> GenerateSSAOKernel(std::mt19937& random)
    {
        static_assert(Count > 0);
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        SSAOKernel<Count> kernel;
        for (std::size_t i = 0; i < Count; ++i)
        {
            // Preserve the original MSVC order explicitly instead of relying on argument evaluation.
            const float z = unit(random);
            const float y = unit(random) * 2.0f - 1.0f;
            const float x = unit(random) * 2.0f - 1.0f;
            glm::vec3 sample(x, y, z);
            if (glm::dot(sample, sample) < 0.000001f)
                sample = glm::vec3(0, 0, 1);

            const float fraction = Count > 1 ? float(i) / float(Count - 1) : 0.0f;
            const float scale = 0.1f + 0.9f * fraction * fraction;
            kernel[i] = glm::vec4(glm::normalize(sample) * unit(random) * scale, 0);
        }
        return kernel;
    }

    template <int Size>
    Imaging::ImageData GenerateSSAONoise(std::mt19937& random)
    {
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        return Imaging::GenerateRgba8<Size>([&](int, int)
        {
            const float angle = unit(random) * glm::two_pi<float>();
            return Imaging::Rgba8{Imaging::Unorm8(std::cos(angle) * 0.5f + 0.5f),
                                  Imaging::Unorm8(std::sin(angle) * 0.5f + 0.5f), 0, 255};
        });
    }
} // namespace Eugenix::Sampling
