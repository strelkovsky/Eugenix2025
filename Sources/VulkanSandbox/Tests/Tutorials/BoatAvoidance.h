#pragma once

#include "BoatAutopilot.h"
#include "BoatDrive.h"
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // Receding-horizon local steering. Forecasts work on copies and never
    // advance the actual route, apply impulses or alter the selected boat.
    struct BoatAvoidance
    {
        using vec2 = glm::vec2;
        struct Vessel
        {
            Hulls::Box box;
            vec2 speed;
            float yaw;
            enum Motion { Drifting, Powered, Moored } motion = Drifting;
        };

        static constexpr int steps = 60, recheck = 3;
        static constexpr float interval = .05f;
        struct Forecast
        {
            std::array<vec2, steps> points{};
            float score{};
            int count{};
            bool traffic{};
        };

        bool enabled = true;
        std::vector<Vessel> others;
        Forecast path;
        vec2 danger{};
        int maneuvers{}, traffic{}, shoals{}, stops{};
        bool avoiding{}, stopping{}, boatRisk{};
        float delay{};

        void reset()
        {
            delay = 0.f;
            turn = {};
            avoiding = stopping = false;
        }

        bool due(const BoatRoute& route, float dt)
        {
            delay -= dt;
            return route.pending() && (delay <= 1e-5f || route.next != waypoint || route.points[route.next] != goal);
        }

        // Use the same snapshot for every candidate. Only passive hulls
        // relax towards the current. Extrapolate powered hulls at their
        // measured ground speed, allowing the observed turn to decay.
        void predict(vec2 flow, float drag)
        {
            contacts.resize(others.size());
            for (size_t j = 0; j < others.size(); ++j)
            {
                const auto& other = others[j];
                for (int i = 0; i < steps; ++i)
                {
                    const float t = (i + 1) * interval;
                    auto& box = contacts[j][i];
                    box = other.box;
                    if (other.motion == Vessel::Moored)
                        continue;
                    const float turn = other.yaw * (-std::expm1(-2.f * t) * .5f);
                    if (other.motion == Vessel::Powered)
                        box.center += flow * t + Hulls::turn(other.speed - flow, .5f * turn) * t;
                    else
                        box.center += flow * t + (other.speed - flow) * (-std::expm1(-drag * t) / drag);
                    box.right = Hulls::turn(box.right, turn);
                }
            }
        }

        struct Action
        {
            float thrust{}, rudder{};
            int duration{};
            int backing{};
        };

        void plan(const BoatAutopilot& pilot, const BoatRoute& route, Vessel start, Hulls::Drive drive,
                  vec2 flow, float radius, const auto& navigable,
                  const BoatHybridPath* hybrid = nullptr)
        {
            if (!route.pending())
                return reset();
            const bool follow = avoiding && !stopping && waypoint == route.next && goal == route.points[route.next];
            waypoint = route.next;
            goal = route.points[waypoint];
            delay = interval * recheck;
            predict(flow, drive.drag);

            const auto forecast = [&](Action action)
            {
                Vessel self = start;
                auto test = pilot;
                auto tour = route;
                Forecast result;
                for (int i = 0; i < steps; ++i)
                {
                    auto& box = self.box;
                    vec2 command = test.step(tour, box.right, self.speed, flow, self.yaw, drive.drag,
                                             drive.fullSpeed(), radius, interval, hybrid);
                    if (i < action.duration && tour.next == route.next)
                        command = control(action, self, drive, flow, pilot.cruise, i);

                    // Once the simulated lines are fast, contacts still move,
                    // but the current can no longer carry us into the bank.
                    if (test.mode != BoatAutopilot::Docked)
                    {
                        const float yaw = self.yaw;
                        box.center += drive.advance(self.speed, self.yaw, flow, box.right, interval, command);
                        box.right = Hulls::turn(box.right, .5f * interval * (self.yaw + yaw));
                    }
                    result.points[i] = box.center;
                    if (!navigable(box))
                        return result;
                    auto padded = box;
                    padded.half += vec2(.017f);
                    for (const auto& contact : contacts)
                    {
                        if (Hulls::intersect(padded, contact[i]))
                        {
                            result.traffic = true;
                            return result;
                        }
                    }
                    ++result.count;
                    tour.advance(route.boat, box.center, radius, hybrid && hybrid->docking());
                    result.score += tour.remaining / steps;
                }
                result.score += tour.remaining + .025f * std::abs(self.yaw);
                return result;
            };

            if (follow && turn.duration > recheck)
            {
                turn.duration -= recheck;
                turn.backing = std::max(0, turn.backing - recheck);
                path = forecast(turn);
                if (path.count == steps)
                    return;
            }

            path = forecast({});
            const bool previous = avoiding;
            avoiding = stopping = false;
            if (path.count == steps)
                return;
            danger = path.points[path.count];
            boatRisk = path.traffic;
            if (boatRisk)
                ++traffic;
            else
                ++shoals;

            // Prefer early progress and a short intervention. Penalize
            // reversing the helm on consecutive planning ticks.
            float best = std::numeric_limits<float>::max();
            Action choice{};
            for (int duration : {12, 27, 46})
            {
                for (float thrust : {1.f, .5f, 0.f, -.65f})
                {
                    for (float rudder : {0.f, 1.f, -1.f, .5f, -.5f})
                    {
                        if (thrust == 0.f && rudder != 0.f)
                            continue;
                        const Action candidate{thrust, rudder, duration};
                        const Forecast trial = forecast(candidate);
                        if (trial.count < steps)
                            continue;
                        const float change = previous ? std::abs(turn.rudder - rudder) * .035f : 0.f;
                        // Prefer starboard when two powered vessels meet.
                        // A safe port turn remains available in confined water.
                        const float port = boatRisk && start.motion == Vessel::Powered && rudder < 0.f ? .18f : 0.f;
                        const float cost = trial.score + change + duration * .001f + port;
                        if (cost < best)
                        {
                            best = cost;
                            path = trial;
                            choice = candidate;
                        }
                    }
                }
            }
            // If simply waiting wins against every forward turn, make
            // room astern first, then swing the bow past the obstruction.
            if (boatRisk && choice.thrust == 0.f && glm::length(start.speed) < .02f)
            {
                best = std::numeric_limits<float>::max();
                for (int backing : {15, 24, 30})
                    for (float side : {1.f, -1.f})
                    {
                        const Action escape{1.f, side, backing + 25, backing};
                        const Forecast trial = forecast(escape);
                        if (trial.count == steps && trial.score < best)
                        {
                            best = trial.score;
                            path = trial;
                            choice = escape;
                        }
                    }
            }
            if (!previous)
                ++maneuvers;
            avoiding = true;
            stopping = choice.duration == 0;
            if (stopping)
            {
                ++stops;
                path.count = 0;
            }
            turn = choice;
        }

        vec2 command(const Vessel& vessel, Hulls::Drive drive, vec2 flow, float cruise) const
        {
            return control(turn, vessel, drive, flow, cruise);
        }

      private:
        std::vector<std::array<Hulls::Box, steps>> contacts;
        size_t waypoint{};
        vec2 goal{};
        Action turn{};

        static vec2 control(Action action, const Vessel& vessel, Hulls::Drive drive, vec2 flow, float cruise, int i = 0)
        {
            if (i < action.backing)
                action = {-.8f, -action.rudder * .65f};
            const auto bow = -Hulls::perpendicular(vessel.box.right);
            const float surge = dot(vessel.speed - flow, bow);
            const float target = action.thrust * std::min(drive.fullSpeed(), cruise);
            return {BoatAutopilot::throttle(target, surge, drive.drag, drive.fullSpeed()), action.rudder};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
