#pragma once

#include <array>
#include <glm/gtc/matrix_transform.hpp>

namespace Eugenix::Sandbox::Scenes
{
    enum class Surface
    {
        Lit,
        Emissive,
        Checker
    };

    struct Object
    {
        glm::mat4 model;
        glm::vec3 color;
        Surface surface = Surface::Lit;
    };

    inline Object Box(glm::vec3 position, glm::vec3 scale, glm::vec3 color, float yaw = 0.0f,
                      Surface surface = Surface::Lit, float roll = 0.0f)
    {
        auto model = glm::translate(glm::mat4(1.0f), position);
        if (yaw != 0.0f)
            model = glm::rotate(model, yaw, glm::vec3(0, 1, 0));
        if (roll != 0.0f)
            model = glm::rotate(model, roll, glm::vec3(0, 0, 1));
        return {glm::scale(model, scale), color, surface};
    }

    inline Object Lamp(glm::vec3 position, float size, glm::vec3 color = glm::vec3(1.0f))
    {
        return Box(position, glm::vec3(size), color, 0.0f, Surface::Emissive);
    }
} // namespace Eugenix::Sandbox::Scenes
