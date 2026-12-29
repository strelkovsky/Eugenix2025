#pragma once

#include "BoatDrive.h"
#include "BoatRoute.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One steering target and a speed envelope over the visible fairway.
    // The preview ends at the current itinerary waypoint or the first
    // obstructed shortcut. Neither the boat nor its forecast skips a leg.
    struct BoatTurnPlan
    {
        using Point = glm::vec2;
        Point aim{};
        float speed{}, curvature{};

        static float bend(Point a, Point b, Point c)
        {
            const Point u = b - a, v = c - b;
            const float length = glm::length(u) * glm::length(v);
            if (length < 1e-8f)
                return 0.f;
            // A reversal has no finite circumcircle.
            if (dot(u, v) < -.999f * length)
                return Hulls::Drive::steering;
            return 2.f * std::abs(u.x * v.y - u.y * v.x) / (length * std::max(distance(a, c), 1e-5f));
        }

        static BoatTurnPlan preview(const BoatRoute& route, float cruise, float surge, float braking)
        {
            const Point here = route.position;
            BoatTurnPlan plan{route.points[route.next], cruise};
            // About a quarter circle at full rudder, plus lead for
            // yaw and lateral drag to respond at the current speed.
            const float look = .45f + .30f * std::abs(surge);
            float travel = route.distance;
            bool found = travel >= look;
            for (size_t i = route.next; i + 1 < route.preview; ++i)
            {
                const Point a = i == route.next ? here : route.points[i - 1];
                const Point b = route.points[i], c = route.points[i + 1];
                const float k = bend(a, b, c);
                if (k > .001f)
                {
                    // Lateral acceleration and maximum yaw rate bound
                    // corner speed. Propagate that limit back to the hull.
                    const float corner = std::max(.16f, std::min(std::sqrt(.14f / k), Hulls::Drive::maxYaw / k));
                    const float runway = std::max(0.f, travel - look);
                    const float limit = std::sqrt(corner * corner + 2.f * braking * runway);
                    if (limit < plan.speed)
                    {
                        plan.speed = limit;
                        plan.curvature = k;
                    }
                }
                if (!found)
                {
                    plan.aim = c;
                    if (distance(here, c) >= look)
                    {
                        const Point d = c - b;
                        const float squared = std::max(dot(d, d), 1e-12f);
                        const float t = dot(here - b, d) / squared;
                        const Point normal = b + t * d - here;
                        const float h = std::max(0.f, look * look - dot(normal, normal));
                        plan.aim = b + d * std::clamp(t + std::sqrt(h / squared), 0.f, 1.f);
                        found = true;
                    }
                }
                travel += distance(b, c);
                if (found && travel > look + cruise * cruise / (2.f * braking))
                    break;
            }
            return plan;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
