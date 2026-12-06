#pragma once

#include <glm/geometric.hpp>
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
}
