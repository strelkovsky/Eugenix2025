#pragma once

#include <glm/glm.hpp>

namespace Eugenix::Geometry
{
    // Given a unit normal and surface derivatives, pack T and the sign of B = sign * cross(N, T).
    inline glm::vec4 CalculateTangentBasis(glm::vec3 normal, glm::vec3 du, glm::vec3 dv)
    {
        // Keep the degeneracy threshold independent of the surface scale.
        const auto magnitude = glm::abs(du);
        const float scale = glm::max(magnitude.x, glm::max(magnitude.y, magnitude.z));
        if (scale > 0.0f)
            du /= scale;

        glm::vec3 tangent = du - normal * glm::dot(normal, du);
        if (glm::dot(tangent, tangent) < 1.e-12f)
        {
            // A collapsed U derivative still needs a finite, perpendicular tangent.
            const auto axis = glm::abs(normal.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            tangent = axis - normal * glm::dot(normal, axis);
        }
        tangent = glm::normalize(tangent);
        const float sign = glm::dot(glm::cross(normal, tangent), dv) < 0.0f ? -1.0f : 1.0f;
        return {tangent, sign};
    }
} // namespace Eugenix::Geometry
