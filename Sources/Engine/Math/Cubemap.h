#pragma once
#include "Engine/Math/Projection.h"

#include <glm/glm.hpp>
#include <array>
#include <cstddef>

namespace Eugenix::Math::Cubemap
{
    struct Face
    {
        glm::vec3 forward, up;
    };

    // Layer order: +X, -X, +Y, -Y, +Z, -Z. Increasing t follows the view's up axis.
    inline const std::array<Face, 6> Faces = {{
        {{ 1, 0, 0}, {0, -1,  0}},
        {{-1, 0, 0}, {0, -1,  0}},
        {{ 0, 1, 0}, {0,  0,  1}},
        {{ 0,-1, 0}, {0,  0, -1}},
        {{ 0, 0, 1}, {0, -1,  0}},
        {{ 0, 0,-1}, {0, -1,  0}}
    }};

    // s and t are signed coordinates in [-1, 1].
    inline glm::vec3 FaceDirection(std::size_t face, float s, float t)
    {
        const auto& [forward, up] = Faces[face];
        const auto right = glm::cross(forward, up);
        return glm::normalize(forward + right * s + up * t);
    }

    inline glm::vec3 TexelDirection(std::size_t face, int x, int y, int size)
    {
        const float s = 2.0f * (float(x) + 0.5f) / size - 1.0f;
        const float t = 2.0f * (float(y) + 0.5f) / size - 1.0f;
        return FaceDirection(face, s, t);
    }

    using Matrices = std::array<glm::mat4, 6>;

    // Both sandbox shadow shaders expect clip depth [-1, 1] before the Vulkan remap.
    inline Matrices ViewProjectionsNO(const glm::vec3& origin, float nearPlane, float farPlane)
    {
        const auto projection = Math::PerspectiveNO(glm::radians(90.0f), 1.0f, nearPlane, farPlane);
        Matrices matrices;
        for (std::size_t face = 0; face < Faces.size(); ++face)
        {
            const auto& [forward, up] = Faces[face];
            matrices[face] = projection * glm::lookAtRH(origin, origin + forward, up);
        }
        return matrices;
    }
} // namespace Eugenix::Math::Cubemap
