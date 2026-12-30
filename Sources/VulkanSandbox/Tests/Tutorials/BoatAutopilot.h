#pragma once

#include "BoatTurnPlan.h"
#include "BoatHybridPath.h"
#include <cstdio>

namespace Eugenix::Vulkan::Tutorial
{
    // Commands only. The same thrust, drag, rudder and collision solver runs
    // for the human and the pilot. All speeds are in scene units per second.
    struct BoatAutopilot
    {
        enum Mode { Off, Following, Braking, Arrived, Docked, NoRoute, NoPath, Unsafe, Stalled, Manual };
        Mode mode = Off;
        int boat = -1;
        static constexpr float defaultSpeed = .36f;
        float cruise = defaultSpeed;
        float approachLimit{}; // Temporary ground-speed cap, also copied into avoidance forecasts.

        size_t cursor{};
        bool aligning{};
        BoatTurnPlan turn{};
        unsigned limited{}, tracking{};
        float shortest = std::numeric_limits<float>::max(), longest{}, peakError{};
        float lowest = std::numeric_limits<float>::max();

        void reportTurns(size_t hull) const
        {
            std::printf("glTF turns | hull %zu | limited %u | minimum %.4f | cruise %.4f\n",
                        hull + 1, limited, limited ? lowest : cruise, cruise);
            if (tracking)
                std::printf("glTF pursuit | hull %zu | steps %u | lookMin %.5f | lookMax %.5f | peakXTE %.5f\n",
                            hull + 1, tracking, shortest, longest, peakError);
        }

        bool astern() const { return reverse; }
        float timeWithoutProgress() const { return stalled; }
        bool active() const { return mode == Following || mode == Braking; }

        const char* status() const
        {
            switch (mode)
            {
            case Following: return reverse ? "AP ASTERN" : "AP TRACK";
            case Braking: return "AP BRAKE";
            case Docked: return "DOCKED";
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
            approachLimit = 0.f;
            turn = {};
            boat = selected;
            waypoint = BoatRoute::capacity;
            reverse = aligning = false;
            settled = stalled = 0.f;
            revision = 0;
            cursor = 0;
        }

        // Invert the linear drag model with bounded speed correction.
        static float throttle(float target, float surge, float drag, float fullSpeed)
        {
            return std::clamp((target + (target - surge) * (4.f / drag)) / fullSpeed, -1.f, 1.f);
        }

        glm::vec2 step(const BoatRoute& route, glm::vec2 right, glm::vec2 velocity, glm::vec2 flow,
                       float yawRate, float drag, float fullSpeed, float radius, float dt,
                       const BoatHybridPath* path = nullptr)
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
            aligning = false;
            if (!path || !path->docking())
                settled = 0.f;
            if (path && path->goal == goal && !path->samples.empty() &&
                (path->samples.size() > 1 || path->docking()))
                return track(*path, route, right, velocity, flow, yawRate, surge, drag, fullSpeed, radius, dt);
            if (revision)
            {
                revision = 0;
                waypoint = BoatRoute::capacity;
            }
            const bool turns = route.next < route.preview;
            turn = turns ? BoatTurnPlan::preview(route, cruise, surge, .5f * drag * fullSpeed)
                         : BoatTurnPlan{goal, cruise};
            const auto delta = turn.aim - route.position;
            const float chord = turns ? glm::length(delta) : route.distance;
            if (waypoint != route.next || goal != destination)
            {
                waypoint = route.next;
                destination = goal;
                best = route.distance;
                stalled = 0.f;
                // Latch the gear for a leg so a target abeam cannot cause
                // repeated forward/reverse changes as the hull swings.
                reverse = glm::dot(delta, bow) < -.5f * chord;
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

            float speed = approachLimit > 0.f ? std::min(turn.speed, approachLimit) : turn.speed;
            if (turn.speed < cruise)
            {
                ++limited;
                lowest = std::min(lowest, turn.speed);
            }
            if (route.next + 1 == route.count)
            {
                // Leave room for braking on approach to the arrival circle.
                const float runway = std::max(0.f, route.distance - radius * .75f);
                speed = std::min(speed, std::sqrt(drag * fullSpeed * runway));
            }
            // Steer into a cross-current. Reserve a little headway even
            // when the requested ground speed is below the following current.
            const glm::vec2 track = delta / std::max(chord, 1e-6f);
            const glm::vec2 aim = track * speed - flow;
            const float ahead = std::max(.04f, glm::dot(aim, track));
            const glm::vec2 across(-track.y, track.x);
            const glm::vec2 desired = track * ahead + across * glm::dot(aim, across);
            const float gear = reverse ? -1.f : 1.f;
            const float angle = std::atan2(gear * glm::dot(desired, right), gear * glm::dot(desired, bow));
            if (turns)
            {
                // Pure pursuit. The rudder acts on signed through-water
                // speed, so its sign must reverse when travelling astern.
                if (turn.lookahead > 0.f)
                {
                    ++tracking;
                    shortest = std::min(shortest, turn.lookahead);
                    longest = std::max(longest, turn.lookahead);
                    peakError = std::max(peakError, std::abs(turn.lateral));
                    turn.correction *= glm::smoothstep(.08f, .22f, chord);
                }
                const float heading = angle - turn.correction;
                const float curve = 2.f * std::sin(std::clamp(heading, -1.57f, 1.57f)) / std::max(chord, .14f);
                // Reserve 5% for yaw lag on radius-constrained fairways.
                // This limits nominal curvature through water, not drift.
                const float limit = route.turnRadius > 0.f
                                      ? std::min(1.f, .95f / (route.turnRadius * Hulls::Drive::steering)) : 1.f;
                const float rudder = std::clamp(gear * curve / Hulls::Drive::steering, -limit, limit);
                const float target = std::min(fullSpeed, glm::length(desired));
                return {throttle(gear * target, surge, drag, fullSpeed), rudder};
            }
            const float target = std::min(fullSpeed, glm::length(desired)) * std::clamp(std::cos(angle), .45f, 1.f);
            const float rudder = std::clamp(gear * (3.4f * angle - .48f * yawRate), -1.f, 1.f);
            return {throttle(gear * target, surge, drag, fullSpeed), rudder};
        }

      private:
        // Slow the boat relative to the quay, not the moving water.
        // Fade out lateral correction in the last few centimetres so that
        // a small position error cannot demand a last-second U-turn.
        glm::vec2 dock(const BoatHybridPath& path, const BoatRoute& route, glm::vec2 right,
                       glm::vec2 velocity, glm::vec2 flow, float yawRate, float drag,
                       float fullSpeed, float radius, float dt)
        {
            const auto delta = path.goal - route.position;
            const auto bow = -Hulls::perpendicular(right);
            const float along = dot(delta, -Hulls::perpendicular(path.dockRight));
            const float lateral = dot(delta, path.dockRight);
            const float error = path.headingError(right);
            const float surge = dot(velocity - flow, bow);
            const float gear = reverse ? -1.f : 1.f;
            const float fade = std::clamp((std::abs(along) - .07f) / .16f, 0.f, 1.f);
            const float correction = std::clamp(gear * lateral * 5.f, -.35f, .35f) * fade;
            const float limit = std::min(cruise, .18f);
            const float speed = std::clamp(1.7f * along, -limit, limit);
            const float desired = speed - dot(flow, bow);
            const float authority = std::clamp(surge * Hulls::Drive::steering, -Hulls::Drive::maxYaw, Hulls::Drive::maxYaw);
            const float turn = 3.f * (error + correction) - .55f * yawRate;
            const float rudder = std::abs(authority) < .008f ? 0.f : std::clamp(turn / authority, -1.f, 1.f);

            if (route.distance <= std::min(radius, .05f) && std::abs(error) <= glm::radians(5.f) &&
                glm::length(velocity) < .045f && std::abs(yawRate) < .05f)
            {
                if ((settled += dt) >= .25f)
                {
                    mode = Docked;
                    return {};
                }
            }
            else
                settled = 0.f;
            return {throttle(desired, surge, drag, fullSpeed), rudder};
        }

        // Pure pursuit on a single gear segment. Never look through a
        // direction change, even if a later arc passes near the boat.
        glm::vec2 track(const BoatHybridPath& path, const BoatRoute& route, glm::vec2 right,
                        glm::vec2 velocity, glm::vec2 flow, float yawRate, float surge, float drag,
                        float fullSpeed, float radius, float dt)
        {
            const auto& points = path.samples;
            if (revision != path.revision)
            {
                revision = path.revision;
                cursor = 0;
                best = points.back().length;
                settled = 0.f;
                stalled = 0.f;
            }
            const auto here = route.position;
            size_t end = std::min(cursor + 1, points.size() - 1);
            const int direction = points[end].gear;
            while (end + 1 < points.size() && points[end + 1].gear == direction)
                ++end;
            while (cursor + 1 < end && distance(here, points[cursor + 1].pose.center) <=
                                       distance(here, points[cursor].pose.center))
                ++cursor;

            const bool shift = end + 1 < points.size();
            const auto stop = shift ? points[end].pose.center : path.goal;
            const float remaining = points.back().length - points[cursor].length +
                                    distance(here, points[cursor].pose.center);
            if (remaining < best - .005f)
            {
                best = remaining;
                stalled = 0.f;
            }
            else if ((stalled += dt) >= 6.f)
            {
                mode = Stalled;
                return {};
            }

            reverse = direction < 0;
            aligning = path.docking() && !shift && (points.size() == 1 || remaining <= .32f);
            if (aligning)
                return dock(path, route, right, velocity, flow, yawRate, drag, fullSpeed, radius, dt);
            settled = 0.f;
            const float range = distance(here, stop);
            if (shift && points[end].length - points[cursor].length < .1f && range < .05f)
            {
                if (std::abs(surge) < .02f)
                    cursor = end;
                return {throttle(0.f, surge, drag, fullSpeed), 0.f};
            }

            size_t look = cursor + 1;
            const float ahead = .15f + .2f * std::abs(surge);
            while (look < end && points[look].length < points[cursor].length + ahead)
                ++look;
            const auto delta = (look == end ? stop : points[look].pose.center) - here;
            const float chord = std::max(glm::length(delta), .001f);
            float speed = std::min(cruise, reverse ? .24f : .45f);
            if (look == end && (shift || route.next + 1 == route.count))
            {
                const float runway = std::max(.003f, range - (shift ? .035f : radius * .75f));
                speed = std::min(speed, std::sqrt(drag * fullSpeed * runway));
            }
            // Leave time for the rudder and lateral drag to respond on tight bends.
            if (std::abs(dot(points[look].pose.right, Hulls::perpendicular(right))) > .32f)
                speed = std::min(speed, .26f);
            const auto aim = delta * (speed / chord) - flow;
            const float gear = float(direction);
            const float angle = std::atan2(gear * dot(aim, right), -gear * dot(aim, Hulls::perpendicular(right)));
            const float curvature = 2.f * std::sin(std::clamp(angle, -1.57f, 1.57f)) / std::max(chord, .12f);
            const float rudder = std::clamp(gear * curvature / Hulls::Drive::steering, -1.f, 1.f);
            const float target = std::clamp(glm::length(aim), .04f, fullSpeed);
            return {throttle(gear * target, surge, drag, fullSpeed), rudder};
        }

        unsigned revision{};
        size_t waypoint = BoatRoute::capacity;
        glm::vec2 destination{};
        bool reverse{};
        float best{}, stalled{}, settled{};
    };
} // namespace Eugenix::Vulkan::Tutorial
