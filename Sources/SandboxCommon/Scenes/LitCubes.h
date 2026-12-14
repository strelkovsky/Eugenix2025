#pragma once

#include <array>
#include <glm/gtc/matrix_transform.hpp>

namespace Eugenix::Sandbox::Scenes
{
    inline const std::array<glm::vec3, 10> cubePositions = {
        glm::vec3(0.0f, 0.0f, 0.0f),     glm::vec3(2.0f, 5.0f, -15.0f), glm::vec3(-1.5f, -2.2f, -2.5f),
        glm::vec3(-3.8f, -2.0f, -12.3f), glm::vec3(2.4f, -0.4f, -3.5f), glm::vec3(-1.7f, 3.0f, -7.5f),
        glm::vec3(1.3f, -2.0f, -2.5f),   glm::vec3(1.5f, 2.0f, -2.5f),  glm::vec3(1.5f, 0.2f, -1.5f),
        glm::vec3(-1.3f, 1.0f, -1.5f)};

    inline glm::mat4 CubeModel(std::size_t index, float time)
    {
        const float angle = index % 3 == 0 ? time * 25.0f : float(index) * 20.0f;
        const auto model = glm::translate(glm::mat4(1), cubePositions[index]);
        return glm::rotate(model, glm::radians(angle), glm::normalize(glm::vec3(1, .3f, .5f)));
    }
} // namespace Eugenix::Sandbox::Scenes
