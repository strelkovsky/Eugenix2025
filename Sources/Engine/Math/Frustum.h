#pragma once

#include "Bounds.h"
#include <array>
#include <cmath>
#include <optional>

namespace Eugenix::Math::Frustum
{
    // NDC depth of the near plane. The far plane is at +1 in both conventions.
    inline constexpr float NearNO = -1.0f;
    inline constexpr float NearZO = 0.0f;

    using Planes = std::array<glm::vec4, 6>;
    using Corners = std::array<glm::vec3, 8>;

    inline Planes ExtractPlanes(const glm::mat4& viewProjection, float nearClip)
    {
        const auto r = glm::transpose(viewProjection);
        Planes planes = {r[3] + r[0], r[3] - r[0], r[3] + r[1], r[3] - r[1],
                         r[2] - nearClip * r[3], r[3] - r[2]};
        for (auto& plane : planes)
        {
            // An infinite far plane has no normal. A zero plane never rejects a sphere.
            const float length = glm::length(glm::vec3(plane));
            if (length > 0 && std::isfinite(length))
                plane /= length;
            else
                plane = glm::vec4(0);
        }
        return planes;
    }

    inline bool SphereVisible(const Planes& planes, const glm::vec3& center, float radius)
    {
        for (const auto& plane : planes)
            if (glm::dot(glm::vec3(plane), center) + plane.w < -radius)
                return false;

        return true;
    }

    inline float ProjectedRadius(const BoundingBox& box, const glm::vec3& direction)
    {
        return glm::dot(glm::abs(direction), box.extents);
    }

    inline float ProjectedRadius(const BoundingSphere& sphere, const glm::vec3& direction)
    {
        return sphere.radius * glm::length(direction);
    }

    // Project local bounds on each plane normal. Moving the normal into mesh space
    // also handles non-uniform scale, reflections and shear without inverting the model.
    inline bool Visible(const Planes& planes, const glm::mat4& model, const auto& bounds)
    {
        const auto center = model * glm::vec4(bounds.center, 1);
        const auto toLocal = glm::transpose(glm::mat3(model));
        for (const auto& plane : planes)
        {
            const float distance = glm::dot(plane, center);
            if (distance < 0 && distance < -ProjectedRadius(bounds, toLocal * glm::vec3(plane)))
                return false;
        }
        return true;
    }

    // Bits 0, 1 and 2 of the corner index select right, top and far respectively.
    inline std::optional<Corners> WorldCorners(const glm::mat4& viewProjection, float nearClip)
    {
        const float determinant = glm::determinant(viewProjection);
        if (determinant == 0 || !std::isfinite(determinant))
            return std::nullopt;

        const auto inverse = glm::inverse(viewProjection);
        Corners points;
        for (unsigned i = 0; i < points.size(); ++i)
        {
            const auto corner = inverse * glm::vec4(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1.f : nearClip, 1);
            if (std::abs(corner.w) < 1.e-6f || !std::isfinite(corner.w))
                return std::nullopt;

            points[i] = glm::vec3(corner) / corner.w;
            for (int j = 0; j < 3; ++j)
                if (!std::isfinite(points[i][j]))
                    return std::nullopt;
        }
        return points;
    }
} // namespace Eugenix::Math::Frustum
