#pragma once

#include "BoatRoute.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Commands only. The same thrust, drag, rudder and collision solver runs
    // for the human and the pilot. All speeds are in scene units per second.
    struct BoatAutopilot
    {
        enum Mode { Off, Following, Braking, Arrived, NoRoute, NoPath, Unsafe, Stalled, Manual };
        Mode mode = Off;
        int boat = -1;
        static constexpr float defaultSpeed = .36f;
        float cruise = defaultSpeed;

        bool active() const { return mode == Following || mode == Braking; }

        const char* status() const
        {
            switch (mode)
            {
            case Following: return reverse ? "AP ASTERN" : "AP TRACK";
            case Braking: return "AP BRAKE";
            case Arrived: return "ARRIVED";
            case NoRoute: return "NO ROUTE";
            case NoPath: return "NO PATH";
            case Unsafe: return "AP UNSAFE";
            case Stalled: return "AP STALLED";
            case Manual: return "MANUAL";
            default: return "";
            }
        }

        void engage(int selected)
        {
            mode = Following;
            boat = selected;
            waypoint = BoatRoute::capacity;
            reverse = false;
        }

        // Invert the linear drag model with bounded speed correction.
        static float throttle(float target, float surge, float drag, float fullSpeed)
        {
            return std::clamp((target + (target - surge) * (4.f / drag)) / fullSpeed, -1.f, 1.f);
        }

        glm::vec2 step(const BoatRoute& route, glm::vec2 right, glm::vec2 velocity, glm::vec2 flow,
                       float yawRate, float drag, float fullSpeed, float radius, float dt)
        {
            if (!active())
                return {};
            if (!route.count)
            {
                mode = NoRoute;
                return {};
            }

            const glm::vec2 bow(right.y, -right.x);
            const float surge = glm::dot(velocity - flow, bow);
            if (mode == Braking && route.pending())
            {
                mode = Manual;
                return {};
            }
            if (!route.pending())
            {
                // Brake relative to the water, then release the helm. This is
                // not station keeping: a current can still carry the hull away.
                mode = std::abs(surge) > .008f ? Braking : Arrived;
                return {mode == Braking ? throttle(0.f, surge, drag, fullSpeed) : 0.f, 0.f};
            }

            const auto goal = route.points[route.next];
            const auto delta = goal - route.position;
            if (waypoint != route.next || goal != destination)
            {
                waypoint = route.next;
                destination = goal;
                best = route.distance;
                stalled = 0.f;
                // Latch the gear for a leg so a target abeam cannot cause
                // repeated forward/reverse changes as the hull swings.
                reverse = glm::dot(delta, bow) < -.5f * route.distance;
            }
            if (route.distance < best - .005f)
            {
                best = route.distance;
                stalled = 0.f;
            }
            else if ((stalled += dt) >= 6.f)
            {
                mode = Stalled;
                return {};
            }

            float speed = cruise;
            if (route.next + 1 == route.count)
            {
                // Leave room for braking on approach to the arrival circle.
                const float runway = std::max(0.f, route.distance - radius * .75f);
                speed = std::min(speed, std::sqrt(drag * fullSpeed * runway));
            }
            // Steer into a cross-current. Reserve a little headway even
            // when the requested ground speed is below the following current.
            const glm::vec2 track = delta / std::max(route.distance, 1e-6f);
            const glm::vec2 aim = track * speed - flow;
            const float ahead = std::max(.04f, glm::dot(aim, track));
            const glm::vec2 across(-track.y, track.x);
            const glm::vec2 desired = track * ahead + across * glm::dot(aim, across);
            const float gear = reverse ? -1.f : 1.f;
            const float angle = std::atan2(gear * glm::dot(desired, right), gear * glm::dot(desired, bow));
            const float target = std::min(fullSpeed, glm::length(desired)) * std::clamp(std::cos(angle), .45f, 1.f);
            const float rudder = std::clamp(gear * (3.4f * angle - .48f * yawRate), -1.f, 1.f);
            return {throttle(gear * target, surge, drag, fullSpeed), rudder};
        }

      private:
        size_t waypoint = BoatRoute::capacity;
        glm::vec2 destination{};
        bool reverse{};
        float best{}, stalled{};
    };
} // namespace Eugenix::Vulkan::Tutorial
