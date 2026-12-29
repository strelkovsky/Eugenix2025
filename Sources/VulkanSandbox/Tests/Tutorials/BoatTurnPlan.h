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
        float lookahead{}, lateral{}, correction{};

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

        // Project only onto the recent approach to the active target. On a
        // loop the closest point of the entire itinerary can be a later leg.
        void adapt(const BoatRoute& route, float surge)
        {
            const Point here = route.position;
            float best = std::numeric_limits<float>::max();
            float history = 0.f;
            for (size_t i = route.next; i > 0 && history < .24f; --i)
            {
                const Point a = route.points[i - 1], d = route.points[i] - a;
                const float length = glm::length(d);
                if (length < 1e-5f)
                    continue;
                const Point tangent = d / length;
                const Point offset = here - a;
                const Point error = offset - tangent * std::clamp(dot(offset, tangent), 0.f, length);
                if (dot(error, error) < best)
                {
                    best = dot(error, error);
                    lateral = dot(offset, Hulls::perpendicular(tangent));
                }
                history += length;
            }

            // Estimate the bend independently of the speed cap. Even a
            // slow boat below the cap needs a shorter horizon in a turn.
            const float straight = std::clamp(.32f + .65f * std::abs(surge), .32f, .65f);
            float peak = 0.f, travel = route.distance;
            for (size_t i = route.next; i + 1 < route.preview && travel < straight; ++i)
            {
                const Point a = i ? route.points[i - 1] : here;
                const Point b = route.points[i], c = route.points[i + 1];
                const float weight = 1.f - glm::smoothstep(.15f, straight, travel);
                peak = std::max(peak, weight * bend(a, b, c));
                travel += distance(b, c);
            }
            const float turn = std::min(1.f, peak / Hulls::Drive::steering);
            lookahead = std::max(.22f, straight - .14f * turn - .7f * std::abs(lateral));
            correction = std::clamp(std::atan2(.35f * lateral, lookahead), -.22f, .22f);

            // A waypoint abeam of the lane needs an earlier approach. The
            // projection must stop pulling back to the lane as we leave it.
            // Use remaining path length so nearby loops cannot skip a bend.
            if (route.terminal && route.preview >= 3)
            {
                const Point goal = route.points[route.preview - 1];
                const Point last = route.points[route.preview - 2];
                const Point approach = last - route.points[route.preview - 3];
                const Point exit = goal - last;
                if (dot(approach, exit) < .5f * glm::length(approach) * glm::length(exit))
                {
                    float remaining = route.distance;
                    for (size_t i = route.next + 1; i < route.preview; ++i)
                        remaining += distance(route.points[i - 1], route.points[i]);
                    const float lead = std::clamp(.45f + .3f * std::abs(surge), straight, .65f);
                    const float blend = 1.f - glm::smoothstep(lead, lead + .2f, remaining);
                    lookahead = glm::mix(lookahead, lead, blend);
                    correction *= 1.f - blend;
                }
            }
        }

        static BoatTurnPlan preview(const BoatRoute& route, float cruise, float surge, float braking)
        {
            const Point here = route.position;
            BoatTurnPlan plan{route.points[route.next], cruise};
            // About a quarter circle at full rudder, plus lead for
            // yaw and lateral drag to respond at the current speed.
            if (route.pursuit)
                plan.adapt(route, surge);
            const float look = route.pursuit ? plan.lookahead : .45f + .30f * std::abs(surge);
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
                    // Leave lateral authority for cross-track recovery.
                    const float acceleration = route.pursuit ? .09f : .14f;
                    const float corner = std::max(.16f, std::min(std::sqrt(acceleration / k), Hulls::Drive::maxYaw / k));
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
