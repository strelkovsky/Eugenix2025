#pragma once

#include "BoatDrive.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Eugenix::Vulkan::Tutorial
{
    // Cubic Bezier connector between two directed fairway lanes.
    struct BoatFairwayCurve
    {
        using Point = glm::vec2;
        static constexpr size_t segments = 12;
        Point a, b, c, d;

        static float radius(float requested, float speed)
        {
            return requested > 0.f ? std::max({requested, 1.f / Hulls::Drive::steering,
                                               speed / Hulls::Drive::maxYaw}) : 0.f;
        }

        static float cross(Point u, Point v) { return u.x * v.y - u.y * v.x; }

        Point at(float t) const
        {
            const float s = 1.f - t;
            return a * (s * s * s) + b * (3.f * s * s * t) + c * (3.f * s * t * t) + d * (t * t * t);
        }

        // Bound |P' x P''| / |P'|^3 over the whole curve. Derivatives
        // are convex combinations of their control vectors. Subdivide
        // uncertain intervals instead of relying on the steering samples.
        bool fits(float minimum, int depth = 0) const
        {
            const Point chord = d - a;
            if (dot(chord, chord) < 1e-14f)
                return false;

            const Point axis = normalize(chord);
            const Point u = b - a, v = c - b, w = d - c;
            const float speed = std::min({dot(axis, u), dot(axis, v), dot(axis, w)});
            float bound = 0.f;
            for (Point tangent : {u, v, w})
                for (Point delta : {v - u, w - v})
                    bound = std::max(bound, std::abs(cross(tangent, delta)));

            if (speed > 0.f && 2.f * minimum * bound <= 3.f * speed * speed * speed)
                return true;
            if (depth == 8)
                return false;

            const Point ab = (a + b) * .5f, bc = (b + c) * .5f, cd = (c + d) * .5f;
            const Point left = (ab + bc) * .5f, right = (bc + cd) * .5f;
            const Point middle = (left + right) * .5f;
            return BoatFairwayCurve{a, ab, left, middle}.fits(minimum, depth + 1) &&
                   BoatFairwayCurve{middle, right, cd, d}.fits(minimum, depth + 1);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
