#pragma once

#include <random>
#include <string>

#include <glm/glm.hpp>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    // Upload once after linking. Keep the generator available to the lesson
    // so its rotation noise continues from the same deterministic sequence.
    inline void UploadSSAOKernel(const Render::OpenGL::ShaderProgram& program, int count, std::mt19937& random)
    {
        std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
        for (int i = 0; i < count; ++i)
        {
            glm::vec3 sample(
                distribution(random) * 2.0f - 1.0f,
                distribution(random) * 2.0f - 1.0f,
                distribution(random)
            );
            if (glm::dot(sample, sample) < 0.000001f)
            {
                sample = glm::vec3(0.0f, 0.0f, 1.0f);
            }

            const float fraction = count > 1 ? float(i) / float(count - 1) : 0.0f;
            const float scale = 0.1f + 0.9f * fraction * fraction;
            sample = glm::normalize(sample) * distribution(random) * scale;
            program.SetUniform("kernel[" + std::to_string(i) + "]", sample);
        }
    }
}
