#pragma once

#include "Engine/Math/Bounds.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>

namespace Eugenix::Geometry
{
    struct MeshBounds
    {
        Math::BoundingBox box;
        Math::BoundingSphere sphere;
    };

    namespace Detail
    {
        // Rounding the center to float must not leave the furthest vertex outside.
        inline float RoundExtent(double value)
        {
            constexpr float infinity = std::numeric_limits<float>::infinity();
            if (value > std::numeric_limits<float>::max())
                return infinity;
            const auto result = static_cast<float>(value);
            return result < value ? std::nextafter(result, infinity) : result;
        }

        inline Math::BoundingBox BoxFromLimits(glm::dvec3 low, glm::dvec3 high)
        {
            const glm::vec3 center((low + high) * .5);
            const auto size = glm::max(high - glm::dvec3(center), glm::dvec3(center) - low);
            return {center, {RoundExtent(size.x), RoundExtent(size.y), RoundExtent(size.z)}};
        }
    } // namespace Detail

    // Visit positions twice without copying the vertex stream. All positions must share one space.
    template <std::ranges::forward_range Vertices, class Position = std::identity>
    [[nodiscard]] std::optional<MeshBounds> ComputeBounds(const Vertices& vertices, Position position = {})
    {
        if (std::ranges::empty(vertices))
            return std::nullopt;

        glm::vec3 low(std::numeric_limits<float>::max()), high(-low);
        for (const auto& vertex : vertices)
        {
            const glm::vec3 p(std::invoke(position, vertex));
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                return std::nullopt;
            low = glm::min(low, p);
            high = glm::max(high, p);
        }

        const auto box = Detail::BoxFromLimits(low, high);
        double radiusSquared = 0;
        for (const auto& vertex : vertices)
        {
            const auto offset = glm::dvec3(std::invoke(position, vertex)) - glm::dvec3(box.center);
            radiusSquared = std::max(radiusSquared, glm::dot(offset, offset));
        }

        const float radius = Detail::RoundExtent(std::sqrt(radiusSquared));
        if (!std::isfinite(radius))
            return std::nullopt;
        return MeshBounds{box, {box.center, radius}};
    }

    // Union in a common model space, after the individual CPU streams have been released.
    [[nodiscard]] inline std::optional<MeshBounds> MergeBounds(const MeshBounds& a, const MeshBounds& b)
    {
        const glm::dvec3 ca(a.box.center), cb(b.box.center);
        const glm::dvec3 ea(a.box.extents), eb(b.box.extents);
        const auto box = Detail::BoxFromLimits(glm::min(ca - ea, cb - eb), glm::max(ca + ea, cb + eb));
        const auto radius = Detail::RoundExtent(glm::length(glm::dvec3(box.extents)));
        if (!std::isfinite(radius))
            return std::nullopt;
        return MeshBounds{box, {box.center, radius}};
    }
} // namespace Eugenix::Geometry
