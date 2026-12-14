#pragma once

#include <glm/glm.hpp>

namespace Eugenix::Sandbox
{
    enum class LightType : int
    {
        Directional = 0,
        Point = 1,
        Spot = 2
    };

    struct Light
    {
        LightType type;

        // directional
        glm::vec3 direction;
        // point and spot
        glm::vec3 position;

        glm::vec3 ambient;
        glm::vec3 diffuse;
        glm::vec3 specular;

        // point
        float constant;
        float linear;
        float quadratic;

        // Spot
        float cutOff;
        float outerCutOff;
    };
} // namespace Eugenix::Sandbox
