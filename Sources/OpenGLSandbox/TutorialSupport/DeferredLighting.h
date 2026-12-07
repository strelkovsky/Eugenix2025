#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    // Linear and quadratic coefficients of the point light attenuation polynomial.
    inline constexpr glm::vec2 DeferredPointAttenuation{ 0.35f, 0.44f };

    struct DeferredPointLight
    {
        glm::vec3 position;
        glm::vec3 color;
        float intensity;
        float radius;

        glm::mat4 VolumeModel() const
        {
            return glm::scale(glm::translate(glm::mat4(1.0f), position), glm::vec3(radius));
        }
    };

    inline std::array<DeferredPointLight, 3> MakeDeferredPointLights(float time)
    {
        const auto makeLight = [time](glm::vec3 position, glm::vec3 color, float phase) {
            position.x += 0.4f * std::sin(time + phase);

            constexpr float intensity = 1.5f;
            constexpr float threshold = 0.06f;
            constexpr float linear = DeferredPointAttenuation.x;
            constexpr float quadratic = DeferredPointAttenuation.y;
            const float brightest = std::max({ color.r, color.g, color.b });
            // At the volume boundary, the brightest channel falls to the threshold.
            const float discriminant = linear * linear - 4.0f * quadratic * (1.0f - brightest * intensity / threshold);
            const float radius = (-linear + std::sqrt(discriminant)) / (2.0f * quadratic);
            return DeferredPointLight{ position, color, intensity, radius };
        };

        return {
            makeLight({ -2.0f, 1.1f,  1.0f }, { 1.0f,  0.14f, 0.08f }, 0.0f),
            makeLight({  2.1f, 1.0f,  0.4f }, { 0.08f, 0.35f, 1.0f  }, 2.0f),
            makeLight({  0.0f, 1.6f, -2.0f }, { 0.15f, 1.0f,  0.25f }, 4.0f)
        };
    }

    inline void SetDeferredViewUniforms(const Render::OpenGL::ShaderProgram& program,
        glm::vec2 screenSize, glm::vec3 eyePosition)
    {
        program.SetUniform("positions", 0);
        program.SetUniform("albedo", 1);
        program.SetUniform("normals", 2);
        program.SetUniform("screenSize", screenSize);
        program.SetUniform("eyePosition", eyePosition);
    }

    inline void SetDeferredPointLightUniforms(const Render::OpenGL::ShaderProgram& program,
        const DeferredPointLight& light)
    {
        program.SetUniform("lightPosition", light.position);
        program.SetUniform("lightColor", light.color);
        program.SetUniform("intensity", light.intensity);
    }
}
