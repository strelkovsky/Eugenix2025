#pragma once

#include "BoatAvoidance.h"
#include "BoatNavigation.h"
#include <map>

namespace Eugenix::Vulkan::Tutorial
{
    // One controller per autonomous hull. The selected helm always belongs
    // to the player, including while its own autopilot is disengaged.
    struct BoatTraffic
    {
        static constexpr size_t capacity = 12;
        struct Settings
        {
            bool enabled{}, colregs{};
            BoatChannel channel;
            BoatNetwork network;
            float speed = .28f;
            std::map<size_t, BoatRoute> routes;
        } settings;

        struct Agent
        {
            size_t index{};
            BoatRoute route;
            BoatNavigation navigation;
            BoatAutopilot pilot;
            BoatAvoidance avoid;
            std::optional<vec2> command;
            unsigned reached{}, laps{}, retries{};
            bool missed{};
            float cooldown{};
            vec2 start{};

            void pause()
            {
                command.reset();
                route.boat = -1;
                navigation.reset();
                avoid.reset();
                pilot.mode = BoatAutopilot::Off;
            }

            void retry(bool skip)
            {
                pause();
                if (skip)
                {
                    route.next = (route.next + 1) % route.count;
                    missed = route.next != 0;
                }
                cooldown = .75f;
                ++retries;
            }
        };
        std::vector<Agent> agents;
        unsigned active{};

        float playerCruise{};

        void observe(BoatAvoidance& avoid, const Buoyancy& motion, const Buoyancy::Body& own) const
        {
            using Vessel = BoatAvoidance::Vessel;
            avoid.others.clear();
            for (size_t i = 0; i < motion.bodies.size(); ++i)
            {
                const auto& other = motion.bodies[i];
                if (&other == &own || !other.visible || !other.wet)
                    continue;
                const bool player = i == size_t(motion.settings.boat);
                const auto* agent = find(i);
                const bool starting = settings.colregs && settings.enabled && !player &&
                                      (settings.routes.empty() || settings.routes.contains(i)) &&
                                      (agents.empty() || (agent && !agent->command && agent->cooldown <= 0.f));
                const bool powered = player ? motion.settings.steering : other.aiHelm.has_value() || starting;
                const auto kind = player && motion.moored ? Vessel::Moored :
                                  powered ? Vessel::Powered : Vessel::Drifting;
                const float launch = player ? playerCruise : starting ? settings.speed : 0.f;
                avoid.others.push_back({other.footprint(), other.speed, other.yawRate, kind, i, launch});
            }
        }

        void reset(Buoyancy& motion)
        {
            if (agents.empty())
                return;
            for (auto& hull : motion.bodies)
                hull.aiHelm.reset();
            agents.clear();
            active = 0;
        }

        void update(const InstancedScene& scene, Buoyancy& motion, float dt)
        {
            if (!settings.enabled || !motion.settings.enabled || scene.groundShading.water.y <= 0.f)
                return reset(motion);

            // Do not publish a command until every planner has seen the same
            // pre-integration poses, velocities and previous control ownership.
            for (size_t i = 0; i < motion.bodies.size() && agents.size() < capacity; ++i)
            {
                const auto& hull = motion.bodies[i];
                if (i == size_t(motion.settings.boat) || !hull.wet || !hull.visible || find(i))
                    continue;
                const auto it = settings.routes.find(i);
                if (!settings.routes.empty() && it == settings.routes.end())
                    continue;

                auto& agent = agents.emplace_back();
                agent.index = i;
                const auto box = hull.footprint();
                agent.start = box.center;
                if (it != settings.routes.end())
                    agent.route = it->second;
                else
                {
                    const auto forward = -1.2f * Hulls::perpendicular(box.right);
                    const auto side = .95f * box.right;
                    agent.route.add(box.center + forward);
                    agent.route.add(box.center + forward + side);
                    agent.route.add(box.center + side);
                }
                if (it == settings.routes.end() || agent.route.count == 1)
                    agent.route.add(box.center);
            }

            active = 0;
            for (auto& agent : agents)
            {
                const auto& hull = motion.bodies[agent.index];
                if (agent.index == size_t(motion.settings.boat) || !hull.visible || !hull.wet)
                {
                    agent.pause();
                    continue;
                }
                if (agent.cooldown > 0.f && (agent.cooldown -= dt) > 0.f)
                    continue;
                steer(scene, motion, agent, dt);
                if (agent.command)
                    ++active;
            }
            for (const auto& agent : agents)
                motion.bodies[agent.index].aiHelm = agent.command;
        }

        const Agent* find(size_t index) const
        {
            for (const auto& agent : agents)
                if (agent.index == index)
                    return &agent;
            return nullptr;
        }

        void report(const Buoyancy& motion) const
        {
            if (!settings.enabled)
                return;
            std::printf("glTF traffic | agents %zu | active %u | player %d | overlaps %u\n",
                        agents.size(), active, motion.settings.boat + 1, motion.hullOverlaps);
            for (const auto& agent : agents)
            {
                agent.avoid.rules.report(agent.index);
                agent.navigation.reportChannel(agent.index);
                const auto pos = motion.bodies[agent.index].footprint().center;
                std::printf("glTF AI | hull %zu | powered %d | reached %u | laps %u | retries %u | plans %u | "
                            "detours %u | conflicts %d | maneuvers %d | start %.5f %.5f | position %.5f %.5f\n",
                            agent.index + 1, int(agent.command.has_value()), agent.reached, agent.laps,
                            agent.retries, agent.navigation.plans, agent.navigation.detours,
                            agent.avoid.traffic, agent.avoid.maneuvers, agent.start.x, agent.start.y, pos.x, pos.y);
            }
        }

      private:
        void steer(const InstancedScene& scene, const Buoyancy& motion, Agent& agent, float dt)
        {
            constexpr float arrival = .12f;
            const auto& hull = motion.bodies[agent.index];
            const auto box = hull.footprint();
            vec2 normal;
            const auto safe = [&](const Hulls::Box& candidate)
            {
                return Buoyancy::navigable(scene, candidate, hull.keel, normal);
            };
            if (hull.impact || hull.blocked || !safe(box))
                return agent.retry(false);

            auto& route = agent.route;
            const size_t previous = route.next;
            route.advance(int(agent.index), box.center, arrival);
            const auto passed = unsigned(route.next - previous);
            if (!route.pending())
            {
                route.next = 0;
                route.advance(int(agent.index), box.center, arrival);
                if (!route.pending())
                {
                    route.next = 0;
                    return agent.retry(false);
                }
                if (!agent.missed)
                    ++agent.laps;
                agent.missed = false;
                agent.reached += unsigned(route.next);
            }
            agent.reached += passed;

            auto& pilot = agent.pilot;
            if (!pilot.active())
                pilot.engage(int(agent.index));
            pilot.cruise = settings.speed;
            const auto* guide = agent.navigation.follow(scene, hull, route, dt, false, pilot.cruise, arrival, -1.f,
                                                        settings.channel, settings.network);
            if (!guide)
                return agent.retry(true);

            auto& avoid = agent.avoid;
            const auto flow = scene.interaction.current;
            const auto drive = motion.drive();
            avoid.rules.enabled = settings.colregs;
            const BoatAvoidance::Vessel own{box, hull.speed, hull.yawRate, BoatAvoidance::Vessel::Powered,
                                           agent.index, pilot.cruise};
            if (avoid.due(*guide, dt))
            {
                observe(avoid, motion, hull);
                avoid.plan(pilot, *guide, own, drive, flow, arrival, safe);
            }
            const auto helm = pilot.step(*guide, box.right, hull.speed, flow, hull.yawRate, drive.drag,
                                         drive.fullSpeed(), arrival, dt);
            if (!pilot.active())
                return agent.retry(true);
            agent.command = avoid.controls() ? avoid.command(own, drive, flow, pilot.cruise) : helm;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
