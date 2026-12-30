#pragma once

#include "BoatAvoidance.h"
#include "BoatNavigation.h"
#include "BoatReservations.h"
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
            bool enabled{}, colregs{}, reservations{}, sharedPassage{}, predictive{}, greenWave{}, lookahead{}, adaptive{};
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
            int rank = -1;
            bool missed{}, replanned{};
            unsigned recoveries{};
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
                    replanned = false;
                }
                cooldown = .75f;
                ++retries;
            }
        };
        std::vector<Agent> agents;
        unsigned active{};

        float playerCruise{};
        BoatReservations junctions;
        std::vector<BoatAvoidance::Intent> intents;

        // Sample all hulls before either the player or an AI changes its
        // controls. New routes enter arbitration on the next physics step.
        void coordinate(const Buoyancy& motion, BoatNavigation& player, BoatAvoidance& avoid, vec2 flow, float dt)
        {
            intents.clear();
            if (!settings.reservations || !settings.enabled || !settings.network.enabled)
            {
                junctions.reset();
                return;
            }

            junctions.contacts.assign(motion.bodies.size(), {});
            for (size_t i = 0; i < motion.bodies.size(); ++i)
            {
                const auto& hull = motion.bodies[i];
                if (!hull.wet || !hull.visible)
                    continue;
                const auto box = hull.footprint();
                auto& contact = junctions.contacts[i];
                contact.visible = true;
                contact.position = box.center;
                contact.radius = length(box.half);
                const auto apply = [&](BoatNavigation& nav, float cruise, const BoatAvoidance& steering,
                                       const BoatRoute* patrol = nullptr)
                {
                    const auto& route = nav.sailing;
                    const auto* gate = nav.sailing.approach(nav.next, box.center, contact.radius, cruise);
                    if (settings.lookahead && settings.greenWave)
                    {
                        const size_t node = route.cleared + (gate ? 1 : 0);
                        if (node < route.junctions.size())
                            contact.upcoming = route.junctions[node];
                        if (settings.adaptive && gate)
                        {
                            // Include the return waypoint of a patrol. A short turnaround
                            // can bring the same hull back into the queue almost at once.
                            const auto& last = route.junctions.back();
                            const float clearance = last.radius + contact.radius + .5f * cruise;
                            if (route.cleared + 2 == route.junctions.size())
                                contact.shortExit = distance(nav.destination(), last.center) <= clearance;
                            if (route.cleared + 1 == route.junctions.size())
                            {
                                contact.nearTurn = distance(nav.destination(), last.center) <= clearance;
                                if (patrol && patrol->count > 1 && patrol->pending())
                                {
                                    const auto& back = patrol->points[(patrol->next + 1) % patrol->count];
                                    contact.nearTurn |= distance(back, last.center) <= clearance;
                                }
                            }
                        }
                    }
                    if (gate)
                    {
                        contact.request = *gate;
                        if (settings.predictive)
                        {
                            contact.cruise = cruise;
                            contact.speed = length(hull.speed);
                            contact.maneuvering = steering.avoiding && !steering.stopping;
                            const auto drive = motion.drive();
                            const float deceleration = drive.drag * drive.fullSpeed();
                            // Re-evaluate the stop line every physics step,
                            // including the reaction interval and hull drift.
                            contact.braking = .045f + contact.speed * (.25f + contact.speed / (2.f * deceleration));
                        }
                        if (settings.network.steers() && settings.sharedPassage && nav.guidance().preview)
                            intents.push_back({i, nav.guidance(), cruise});
                    }
                };
                if (i == size_t(motion.settings.boat))
                {
                    if (playerCruise > 0.f)
                        apply(player, playerCruise, avoid);
                }
                else
                    for (auto& agent : agents)
                        if (agent.index == i && agent.command)
                            apply(agent.navigation, settings.speed, agent.avoid, &agent.route);
            }
            const auto prior = junctions.status(motion.settings.boat).rank;
            // Reserve enough through-water speed to steer even into the current.
            const float reserve = std::max({settings.speed, playerCruise, BoatReservations::minimumApproach});
            const bool pace = settings.greenWave && (flow == vec2(0.f) || length(flow) + reserve <= motion.fullSpeed());
            using Horizon = BoatReservations::Horizon;
            const auto horizon = !settings.lookahead || !settings.greenWave ? Horizon::Local :
                                 settings.adaptive ? Horizon::Adaptive : Horizon::Fixed;
            junctions.resolve(dt, settings.sharedPassage, settings.predictive, pace, flow, horizon);
            if (prior != junctions.status(motion.settings.boat).rank)
                avoid.reset();
            for (auto& agent : agents)
            {
                const int rank = junctions.status(agent.index).rank;
                if (rank != agent.rank)
                    agent.avoid.reset();
                agent.rank = rank;
            }
        }

        bool waitAtJunction(size_t id, BoatNavigation& nav, const Hulls::Box& hull, BoatAutopilot& pilot) const
        {
            pilot.approachLimit = 0.f;
            if (!settings.reservations || !settings.enabled || !settings.network.enabled)
                return false;
            const auto* gate = nav.sailing.approach(nav.next, hull.center, length(hull.half), pilot.cruise);
            if (!gate)
                return false;
            // A new plan can appear between arbitration and steering.
            // Stop for one substep until everybody has seen the request.
            if (id >= junctions.contacts.size() || !junctions.contacts[id].request ||
                !junctions.contacts[id].request->sameMovement(*gate))
                return true;
            if (junctions.lookahead)
            {
                const auto& upcoming = junctions.contacts[id].upcoming;
                const size_t next = nav.sailing.cleared + 1;
                if (bool(upcoming) != (next < nav.sailing.junctions.size()) ||
                    (upcoming && !upcoming->sameMovement(nav.sailing.junctions[next])))
                    return true;
            }
            const auto state = junctions.status(id);
            pilot.approachLimit = state.speedLimit;
            return state.holding();
        }

        // Hold ground speed along the keel without teleporting the hull.
        // Cross-current, yaw damping and contact response remain physical.
        static vec2 brake(const Hulls::Box& box, vec2 speed, vec2 flow, Hulls::Drive drive)
        {
            const vec2 bow = -Hulls::perpendicular(box.right);
            const float thrust = BoatAutopilot::throttle(-dot(flow, bow), dot(speed - flow, bow),
                                                         drive.drag, drive.fullSpeed());
            return {thrust, 0.f};
        }

        void observe(BoatAvoidance& avoid, const Buoyancy& motion, size_t avoidId) const
        {
            using Vessel = BoatAvoidance::Vessel;
            avoid.others.clear();
            avoid.intents.clear();
            for (const auto& zone : junctions.zones)
                if (zone.grants.size() > 1 && zone.granted(avoidId))
                    for (const auto& intent : intents)
                        if (intent.id != avoidId && zone.granted(intent.id))
                            avoid.intents.push_back(intent);
            for (size_t i = 0; i < motion.bodies.size(); ++i)
            {
                const auto& other = motion.bodies[i];
                if (i == avoidId || !other.visible || !other.wet)
                    continue;
                const bool player = i == size_t(motion.settings.boat);
                const auto* agent = find(i);
                const bool starting = settings.colregs && settings.enabled && !player &&
                                      (settings.routes.empty() || settings.routes.contains(i)) &&
                                      (agents.empty() || (agent && !agent->command && agent->cooldown <= 0.f));
                const bool powered = player ? motion.settings.steering : other.aiHelm.has_value() || starting;
                const bool held = junctions.status(i).holding() && length(other.speed) < .02f;
                const auto kind = (player && motion.moored) || held ? Vessel::Moored :
                                  powered ? Vessel::Powered : Vessel::Drifting;
                const float launch = player ? playerCruise : starting ? settings.speed : 0.f;
                avoid.others.push_back({other.footprint(), other.speed, other.yawRate, kind, i, launch});
            }
        }

        void reset(Buoyancy& motion)
        {
            junctions.reset();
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
            if (settings.reservations && settings.network.enabled)
                junctions.report();
            std::printf("glTF traffic | agents %zu | active %u | player %d | overlaps %u\n",
                        agents.size(), active, motion.settings.boat + 1, motion.hullOverlaps);
            for (const auto& agent : agents)
            {
                if (agent.recoveries)
                    std::printf("glTF recovery | hull %zu | replans %u\n", agent.index + 1, agent.recoveries);
                agent.avoid.rules.report(agent.index);
                agent.navigation.reportChannel(agent.index);
                if (settings.network.steers())
                    agent.pilot.reportTurns(agent.index);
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
            if (passed)
                agent.replanned = false;
            // A missed arrival circle can leave the pilot orbiting a
            // terminal waypoint. Rebuild the approach once, without
            // consuming the target or releasing a live reservation.
            if (junctions.greenWave && pilot.active() && !agent.replanned && pilot.timeWithoutProgress() >= 1.5f &&
                !agent.avoid.controls() && junctions.status(agent.index).rank < 0 &&
                agent.navigation.current(route) && !agent.navigation.detour())
            {
                agent.replanned = true;
                ++agent.recoveries;
                agent.navigation.reset();
                agent.avoid.reset();
                pilot.engage(int(agent.index));
            }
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
            if (waitAtJunction(agent.index, agent.navigation, box, pilot))
            {
                agent.command = brake(box, hull.speed, flow, drive);
                return;
            }
            avoid.rules.enabled = settings.colregs;
            const BoatAvoidance::Vessel own{box, hull.speed, hull.yawRate, BoatAvoidance::Vessel::Powered,
                                           agent.index, pilot.cruise};
            if (avoid.due(*guide, dt))
            {
                observe(avoid, motion, agent.index);
                avoid.plan(pilot, *guide, own, drive, flow, arrival, safe, nullptr, junctions.status(agent.index).departure);
            }
            const auto helm = pilot.step(*guide, box.right, hull.speed, flow, hull.yawRate, drive.drag,
                                         drive.fullSpeed(), arrival, dt);
            if (!pilot.active())
                return agent.retry(true);
            agent.command = avoid.controls() ? avoid.command(own, drive, flow, pilot.cruise) : helm;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
