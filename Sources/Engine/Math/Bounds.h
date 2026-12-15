#pragma once

#include <glm/glm.hpp>

namespace Eugenix::Math
{
    // Local-space bounds. Extents are half the side lengths along the mesh axes.
    struct BoundingBox
    {
        glm::vec3 center{};
        glm::vec3 extents{};
    };

    struct BoundingSphere
    {
        glm::vec3 center{};
        float radius{};
    };
} // namespace Eugenix::Math
