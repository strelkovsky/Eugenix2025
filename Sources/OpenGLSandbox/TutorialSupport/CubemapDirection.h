#pragma once

#include <array>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec3.hpp>

namespace Eugenix::Tutorial
{
    // OpenGL face order: +X, -X, +Y, -Y, +Z, -Z. Face coordinates range from -1 to 1.
    inline glm::vec3 FaceDirection(int face, float s, float t)
    {
        switch (face)
        {
        case 0: return glm::normalize(glm::vec3( 1.0f, -t, -s));
        case 1: return glm::normalize(glm::vec3(-1.0f, -t,  s));
        case 2: return glm::normalize(glm::vec3( s,  1.0f,  t));
        case 3: return glm::normalize(glm::vec3( s, -1.0f, -t));
        case 4: return glm::normalize(glm::vec3( s, -t,  1.0f));
        default: return glm::normalize(glm::vec3(-s, -t, -1.0f));
        }
    }

    inline std::array<glm::mat4, 6> MakeCubemapViewProjections(
        const glm::vec3& position, float nearPlane, float farPlane)
    {
        const auto projection = glm::perspective(glm::radians(90.0f), 1.0f, nearPlane, farPlane);
        const auto faceMatrix = [&](glm::vec3 direction, glm::vec3 up) {
            return projection * glm::lookAt(position, position + direction, up);
        };

        // OpenGL cubemap layers, in the same order and orientation as FaceDirection.
        return {
            faceMatrix({  1,  0,  0 }, { 0, -1,  0 }),
            faceMatrix({ -1,  0,  0 }, { 0, -1,  0 }),
            faceMatrix({  0,  1,  0 }, { 0,  0,  1 }),
            faceMatrix({  0, -1,  0 }, { 0,  0, -1 }),
            faceMatrix({  0,  0,  1 }, { 0, -1,  0 }),
            faceMatrix({  0,  0, -1 }, { 0, -1,  0 })
        };
    }
}
