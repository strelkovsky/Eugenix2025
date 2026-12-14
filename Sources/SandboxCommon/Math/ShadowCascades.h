#pragma once
#include "Engine/Math/Projection.h"

#include "Engine/Math/Frustum.h"

namespace Eugenix::Sandbox
{
    // OGLDev 49 compares three camera slices with a single full-range shadow map.
    using CascadeMatrices = std::array<glm::mat4, 4>;

    inline std::optional<CascadeMatrices> FitShadowCascades(
        const glm::mat4& view, const glm::mat4& lightView, float verticalFov, float aspect,
        const std::array<float, 4>& distances)
    {
        if (!(aspect > 0 && verticalFov > 0 && distances.front() > 0))
            return std::nullopt;

        CascadeMatrices matrices;
        for (std::size_t i = 0; i < matrices.size(); ++i)
        {
            const bool fullRange = i == matrices.size() - 1;
            const float start = fullRange ? distances.front() : distances[i];
            const float end = fullRange ? distances.back() : distances[i + 1];
            if (!(start < end))
                return std::nullopt;

            const auto projection = Math::PerspectiveNO(verticalFov, aspect, start, end);
            const auto corners = Math::Frustum::WorldCorners(projection * view, Math::Frustum::NearNO);
            if (!corners)
                return std::nullopt;

            glm::vec3 lo(lightView * glm::vec4(corners->front(), 1));
            glm::vec3 hi = lo;
            for (const auto& corner : *corners)
            {
                const glm::vec3 point(lightView * glm::vec4(corner, 1));
                lo = glm::min(lo, point);
                hi = glm::max(hi, point);
            }

            // Keep the original XY guard band and include nearby off-screen shadow casters.
            const glm::vec2 pad = (glm::vec2(hi) - glm::vec2(lo)) * 0.03f + glm::vec2(0.05f);
            constexpr float casterPadding = 30.0f;
            matrices[i] = Math::OrthoNO(lo.x - pad.x, hi.x + pad.x, lo.y - pad.y, hi.y + pad.y,
                                          -hi.z - casterPadding, -lo.z + casterPadding) * lightView;
        }
        return matrices;
    }
} // namespace Eugenix::Sandbox
