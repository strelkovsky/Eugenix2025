#pragma once

#include <glm/gtc/matrix_transform.hpp>

namespace Eugenix::Math
{
    // The bundled GLM 0.9.8 selects clip depth at compile time. Keep these projections
    // right-handed with NDC depth [-1, 1] even under GLM_FORCE_DEPTH_ZERO_TO_ONE.
    inline glm::mat4 PerspectiveNO(float verticalFov, float aspect, float zNear, float zFar)
    {
        auto result = glm::perspectiveRH(verticalFov, aspect, zNear, zFar);
        result[2][2] = -(zFar + zNear) / (zFar - zNear);
        result[3][2] = -2.0f * zFar * zNear / (zFar - zNear);
        return result;
    }

    inline glm::mat4 OrthoNO(float left, float right, float bottom, float top, float zNear, float zFar)
    {
        auto result = glm::orthoRH(left, right, bottom, top, zNear, zFar);
        result[2][2] = -2.0f / (zFar - zNear);
        result[3][2] = -(zFar + zNear) / (zFar - zNear);
        return result;
    }
} // namespace Eugenix::Math
