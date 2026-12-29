#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace Eugenix::Vulkan::Tutorial::Hulls
{
    using glm::vec2;

    inline vec2 perpendicular(vec2 v) { return {-v.y, v.x}; }

    // Oriented box in the horizontal XZ plane, without pitch or roll.
    struct Box
    {
        vec2 center, right, half;

        float radius(vec2 axis) const
        {
            return half.x * std::abs(dot(right, axis)) + half.y * std::abs(dot(perpendicular(right), axis));
        }

        // Project the supporting feature (a corner or an entire edge)
        // onto the tangent. Flat impacts use the midpoint of the shared edge.
        vec2 support(vec2 normal, vec2 tangent) const
        {
            float middle = dot(center, tangent), span = 0.f;
            for (vec2 edge : {right * half.x, perpendicular(right) * half.y})
            {
                const float d = dot(edge, normal);
                if (std::abs(d) < 1e-5f)
                    span += std::abs(dot(edge, tangent));
                else
                    middle += dot(d > 0.f ? edge : -edge, tangent);
            }
            return {middle - span, middle + span};
        }
    };

    struct Contact
    {
        vec2 normal{}, point{};
        float depth = std::numeric_limits<float>::max();
    };

    inline std::optional<Contact> intersect(const Box& a, const Box& b)
    {
        Contact hit;
        for (vec2 axis : {a.right, perpendicular(a.right), b.right, perpendicular(b.right)})
        {
            const float distance = dot(b.center - a.center, axis);
            const float overlap = a.radius(axis) + b.radius(axis) - std::abs(distance);
            if (overlap <= 0.f)
                return std::nullopt;
            if (overlap < hit.depth)
            {
                hit.normal = distance < 0.f ? -axis : axis;
                hit.depth = overlap;
            }
        }

        const vec2 n = hit.normal, t = perpendicular(n);
        const auto x = a.support(n, t), y = b.support(-n, t);
        const float along = .5f * (std::max(x.x, y.x) + std::min(x.y, y.y));
        hit.point = n * (dot(a.center, n) + a.radius(n) - .5f * hit.depth) + t * along;
        return hit;
    }

    struct Participant
    {
        vec2& speed;
        float& yawRate;
        vec2 arm;
        float inverseMass, inverseInertia;

        vec2 velocity() const { return speed + perpendicular(arm) * yawRate; }

        float response(vec2 axis) const
        {
            const float lever = dot(perpendicular(arm), axis);
            return inverseMass + lever * lever * inverseInertia;
        }

        void apply(vec2 impulse) const
        {
            speed += impulse * inverseMass;
            yawRate += dot(perpendicular(arm), impulse) * inverseInertia;
        }
    };

    // Return the incident normal speed for splash generation. Never
    // bounce separating pairs or inject energy into resting contacts.
    inline float resolve(Participant a, Participant b, vec2 normal, float restitution)
    {
        const float closing = dot(a.velocity() - b.velocity(), normal);
        const float response = a.response(normal) + b.response(normal);
        if (closing <= 0.f || response <= 0.f)
            return 0.f;

        const float bounce = closing > .05f ? restitution : 0.f;
        const float impulse = (1.f + bounce) * closing / response;
        a.apply(-normal * impulse);
        b.apply(normal * impulse);

        const vec2 tangent = perpendicular(normal);
        const float slip = dot(a.velocity() - b.velocity(), tangent);
        const float limit = .25f * impulse;
        const float friction = std::clamp(slip / (a.response(tangent) + b.response(tangent)), -limit, limit);
        a.apply(-tangent * friction);
        b.apply(tangent * friction);
        return closing;
    }
} // namespace Eugenix::Vulkan::Tutorial::Hulls
