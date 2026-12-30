#pragma once

#include "BoatNetwork.h"
#include <cstdio>
#include <optional>

namespace Eugenix::Vulkan::Tutorial
{
    // One batch of grants per junction. All controllers read the same
    // decisions until the next physics step. Hull indices are stable.
    struct BoatReservations
    {
        using Point = glm::vec2;
        static constexpr float minimumApproach = .05f;
        enum class Horizon { Local, Fixed, Adaptive };

        struct Contact
        {
            bool visible{};
            Point position{};
            float radius{};
            std::optional<BoatNetwork::Junction> request;
            float cruise{}, speed{}, braking{};
            bool maneuvering{};
            // While between nodes this is the first remaining junction.
            std::optional<BoatNetwork::Junction> upcoming;
            bool shortExit{}, nearTurn{};
        };
        struct Slot
        {
            size_t id{};
            Point source{};
            BoatNetwork::Junction target;
            float radius{}, remaining{};
        };
        struct Grant
        {
            size_t id{};
            BoatNetwork::Junction movement;
            float radius{}, best{}, idle{};
            float timeout = 4.f;
            bool extended{}, beforeExit{};
        };
        struct Zone
        {
            Point center{};
            float radius{};
            std::vector<size_t> line;
            std::vector<Grant> grants;
            bool parallel{}, recovering{};

            bool granted(size_t id) const
            {
                return std::any_of(grants.begin(), grants.end(), [id](const Grant& grant) { return grant.id == id; });
            }
        };
        // A departure survives removal of the queue and a route replan.
        // Keep the entire footprint out until a fresh grant or a clean departure.
        struct Exit
        {
            Point center{};
            float boundary{};
            bool active() const { return boundary > 0.f; }
            bool blocks(Point from, Point to) const
            {
                if (!active())
                    return false;
                // A boat already in the margin must still be able to leave.
                if (distance(from, center) <= boundary + .01f)
                    return dot(to - from, from - center) < 0.f;
                return BoatNetwork::Junction::segmentDistance(center, from, to) <= boundary + .01f;
            }
        };

        struct State
        {
            Exit departure{};
            bool returned{};
            int rank = -1; // 0 is the owner, positive numbers are queue positions.
            unsigned grants{}, waits{};
            float seconds{}, approachSeconds{};
            float speedLimit{}, pacedSeconds{}, stoppedSeconds{}, slow{};
            unsigned stops{};

            // Count sustained stops in the actual ground track. A single
            // low-speed sample during a gear change is not a stop.
            void measureStop(float speed, float dt)
            {
                if (!waiting() || speed >= .02f)
                {
                    slow = 0.f;
                    return;
                }
                stoppedSeconds += dt;
                if (slow < .25f && slow + dt >= .25f)
                    ++stops;
                slow += dt;
            }

            float entry = -1.f, clear = -1.f;
            bool onTrack{};
            bool approaching{}, staged{}, recovering{};
            bool reserved{}, deferred{}, localOnly{};
            float queueAge{};
            bool holding() const { return waiting() && !approaching; }
            bool waiting() const { return rank > 0; }
        };

        std::vector<Contact> contacts;
        std::vector<Zone> zones;
        std::vector<State> states;
        std::vector<Slot> slots;
        unsigned booked{}, promoted{}, cancelled{}, timedOut{}, deferrals{};
        bool lookahead{}, adaptive{};
        unsigned localPasses{}, passages{};
        double elapsed{};
        float longestWait{};

        double passagesPerMinute() const { return elapsed > 0. ? 60. * passages / elapsed : 0.; }
        unsigned releases{}, expired{}, peak{}, simultaneous{};
        unsigned batches{}, parallel{}, maxBatch{}, uncoordinated{};
        unsigned joined{}, approaches{}, guards{}, reentries{};
        unsigned extensions{}, handoffs{}, cleared{};
        Point current{};
        bool predictive{}, greenWave{};

        State status(size_t hull) const
        {
            return hull < states.size() ? states[hull] : State{};
        }

        void reset()
        {
            contacts.clear();
            zones.clear();
            states.clear();
            slots.clear();
            booked = promoted = cancelled = timedOut = deferrals = 0;
            lookahead = adaptive = false;
            localPasses = passages = 0;
            elapsed = 0.;
            longestWait = 0.f;
            releases = expired = peak = simultaneous = 0;
            batches = parallel = maxBatch = uncoordinated = 0;
            joined = approaches = guards = reentries = 0;
            extensions = handoffs = cleared = 0;
            current = {};
            predictive = greenWave = false;
        }

        // A slot protects one downstream movement. It never gives its
        // holder a local rank or permission to enter the destination.
        void refreshSlots(float dt)
        {
            std::erase_if(slots, [&](Slot& slot)
            {
                if (lookahead && slot.id < contacts.size())
                {
                    const auto& boat = contacts[slot.id];
                    const auto& target = slot.target;
                    const bool approaching = boat.request && boat.request->sameMovement(target);
                    const bool enRoute = boat.upcoming && boat.upcoming->sameMovement(target) &&
                        (!boat.request || (boat.request->center == slot.source &&
                         std::any_of(zones.begin(), zones.end(), [&](const Zone& zone)
                         {
                             return zone.center == slot.source && zone.granted(slot.id);
                         })));
                    if (boat.visible && std::abs(boat.radius - slot.radius) < 1e-5f && (approaching || enRoute))
                    {
                        slot.remaining -= dt;
                        if (slot.remaining > 0.f)
                            return false;
                        ++timedOut;
                        return true;
                    }
                }
                ++cancelled;
                return true;
            });
        }

        bool hasRoom(size_t id, const BoatNetwork::Junction& gate) const
        {
            const auto& boat = contacts[id];
            for (const auto& slot : slots)
                if (slot.id != id && slot.target.center == gate.center &&
                    !gate.compatible(slot.target, boat.radius, slot.radius))
                    return false;
            return true;
        }

        // Distant branches should not hold up local traffic. Bound the
        // reservation even if the approaching hull stops making progress.
        float bookingWindow(const Contact& boat) const
        {
            if (!boat.upcoming || boat.upcoming->center == boat.request->center)
                return 0.f;
            const float length = distance(boat.position, boat.request->center) +
                                 distance(boat.request->center, boat.upcoming->center);
            const float speed = std::max(minimumApproach, boat.cruise - glm::length(current));
            const float eta = length / speed;
            return eta <= 8.f ? std::min(12.f, 3.f + 1.5f * eta) : 0.f;
        }

        // Estimate the earliest arrival at the downstream boundary. A
        // competing boat can use the gap if it can clear with a margin.
        bool preferLocal(size_t id) const
        {
            const auto& boat = contacts[id];
            if (bookingWindow(boat) == 0.f)
                return false;
            const auto& next = *boat.upcoming;
            if (boat.shortExit || boat.maneuvering)
                return true;

            const float edge = next.radius + boat.radius;
            const float speed = std::max({minimumApproach, boat.speed, boat.cruise + length(current)});
            const float arrival = (distance(boat.position, next.center) - edge) / speed;
            for (size_t i = 0; i < contacts.size(); ++i)
            {
                const auto& other = contacts[i];
                if (i == id || !other.visible || !other.request || other.request->center != next.center ||
                    next.compatible(*other.request, boat.radius, other.radius))
                    continue;

                const auto& rival = states[i];
                const float crossing = 2.f * (next.radius + other.radius) / std::max(minimumApproach, other.cruise);
                if (other.nearTurn || rival.queueAge >= crossing ||
                    (rival.onTrack && rival.clear >= 0.f && rival.clear + .25f < arrival))
                    return true;
            }
            return false;
        }

        bool canReserve(size_t id) const
        {
            const auto& boat = contacts[id];
            if (!hasRoom(id, *boat.request))
                return false;
            if (bookingWindow(boat) == 0.f)
                return true;
            const auto& next = *boat.upcoming;
            if (!hasRoom(id, next))
                return false;
            for (const auto& zone : zones)
                if (zone.center == next.center)
                {
                    if (zone.recovering)
                        return false;
                    for (const auto& grant : zone.grants)
                        if (!states[id].localOnly && !next.compatible(grant.movement, boat.radius, grant.radius))
                            return false;
                }
            // Even a hull without a route can obstruct the exit.
            for (size_t i = 0; i < contacts.size(); ++i)
                if (i != id && contacts[i].visible &&
                    distance(contacts[i].position, next.center) <= next.radius + contacts[i].radius)
                    return false;
            return true;
        }

        void reserveNext(size_t id, bool available)
        {
            const auto& boat = contacts[id];
            // Consume a slot only on grant, never on approach or prediction.
            promoted += unsigned(std::erase_if(slots, [&](const Slot& slot)
            {
                return slot.id == id && slot.target.sameMovement(*boat.request);
            }));
            if (states[id].localOnly)
            {
                ++localPasses;
                return;
            }
            const float window = available ? bookingWindow(boat) : 0.f;
            if (window == 0.f)
                return;
            slots.push_back({id, boat.request->center, *boat.upcoming, boat.radius, window});
            ++booked;
        }

        void resolve(float dt, bool shared = false, bool forecast = false, bool pace = false,
                     Point flow = {}, Horizon horizon = Horizon::Local)
        {
            predictive = forecast && shared;
            greenWave = predictive && pace;
            current = flow;
            elapsed += dt;
            states.resize(contacts.size());
            lookahead = predictive && horizon != Horizon::Local;
            adaptive = lookahead && horizon == Horizon::Adaptive;
            // Keep a single local queue per hull. Remove cancelled
            // movements before validating downstream reservations.
            for (auto& zone : zones)
            {
                std::erase_if(zone.line, [&](size_t i)
                {
                    return i >= contacts.size() || !contacts[i].visible || !contacts[i].request ||
                           contacts[i].request->center != zone.center;
                });
                std::erase_if(zone.grants, [&](const Grant& grant)
                {
                    if (grant.id < contacts.size())
                    {
                        const auto& boat = contacts[grant.id];
                        if (boat.visible && boat.request && boat.request->sameMovement(grant.movement) &&
                            std::abs(boat.radius - grant.radius) < 1e-5f)
                            return false;
                        const float edge = zone.radius + boat.radius;
                        const auto offset = boat.position - zone.center;
                        const float along = dot(offset, grant.movement.outgoing);
                        const bool departed = boat.visible && along > edge;
                        // A wide right turn can skirt the occupancy circle.
                        // Confirm passage across the outbound clearance plane
                        // within the exit corridor, not just ticket cancellation.
                        if (grant.beforeExit && boat.visible && along > edge + .025f &&
                            length(offset - along * grant.movement.outgoing) <= edge)
                        {
                            ++passages;
                            if (zone.recovering)
                            {
                                zone.recovering = false;
                                ++cleared;
                            }
                        }
                        if (greenWave && departed)
                        {
                            states[grant.id].departure = {zone.center, edge};
                            states[grant.id].returned = false;
                            ++guards;
                        }
                    }
                    ++releases;
                    return true;
                });
            }
            std::erase_if(zones, [](const Zone& zone) { return zone.line.empty(); });

            refreshSlots(dt);

            // Existing requests retain FIFO order. Simultaneous arrivals
            // are appended in hull order, independent of controller order.
            for (size_t i = 0; i < contacts.size(); ++i)
            {
                states[i].speedLimit = 0.f;
                states[i].recovering = false;
                states[i].reserved = false;
                const auto& gate = contacts[i].request;
                if (!adaptive || !contacts[i].visible || !gate)
                    states[i].localOnly = false;
                if (!contacts[i].visible || !gate)
                {
                    states[i].rank = -1;
                    states[i].queueAge = 0.f;
                    states[i].deferred = false;
                    states[i].slow = 0.f;
                    states[i].approaching = states[i].staged = false;
                    states[i].entry = states[i].clear = -1.f;
                    continue;
                }
                auto it = std::find_if(zones.begin(), zones.end(),
                                       [&](const Zone& zone) { return zone.center == gate->center; });
                auto& zone = it == zones.end() ? zones.emplace_back() : *it;
                zone.center = gate->center;
                zone.radius = gate->radius;
                if (std::find(zone.line.begin(), zone.line.end(), i) == zone.line.end())
                {
                    zone.line.push_back(i);
                    states[i].queueAge = 0.f;
                    states[i].slow = 0.f;
                    states[i].approaching = states[i].staged = false;
                }
            }

            // Read a common snapshot before any zone changes grants or ranks.
            if (predictive)
                for (const auto& zone : zones)
                    for (size_t id : zone.line)
                        predict(id, zone);
            if (adaptive)
                for (const auto& zone : zones)
                    for (size_t id : zone.line)
                        if (!zone.granted(id))
                            states[id].localOnly = preferLocal(id);

            for (auto& zone : zones)
                schedule(zone, dt, shared);
            for (const auto& slot : slots)
                states[slot.id].reserved = true;

            for (size_t i = 0; i < states.size(); ++i)
            {
                auto& state = states[i];
                auto& exit = state.departure;
                if (!exit.active())
                    continue;

                const auto& boat = contacts[i];
                const float range = distance(boat.position, exit.center);
                if (!greenWave || !boat.visible || range > 3.f * exit.boundary ||
                    (state.rank == 0 && boat.request && boat.request->center == exit.center))
                {
                    exit = {};
                    state.returned = false;
                    continue;
                }
                // Count physical returns even if this junction has no active queue.
                const bool inside = range <= exit.boundary;
                reentries += inside && !state.returned;
                state.returned = inside;
            }
        }

        // ETA is advisory. Only the real footprint and the reservation
        // protocol can release the junction. Project onto the connector
        // and measure the remaining arc to the outbound clearance plane.
        void predict(size_t id, const Zone& zone)
        {
            const auto& boat = contacts[id];
            const auto& path = *boat.request;
            auto& state = states[id];
            state.entry = state.clear = -1.f;
            state.onTrack = false;
            if (boat.cruise <= 0.f || !path.covers(boat.radius))
                return;

            const float edge = zone.radius + boat.radius;
            const float gap = std::max(0.f, distance(boat.position, zone.center) - edge);
            const float speed = std::max(boat.speed, .65f * boat.cruise);
            state.entry = gap / speed;

            const float plane = edge + .025f;
            float best = std::numeric_limits<float>::max(), station = 0.f, exit = 0.f;
            float length = 0.f;
            for (size_t i = 1; i < path.count; ++i)
            {
                const Point a = path.track[i - 1], b = path.track[i];
                const float step = distance(a, b);
                if (step < 1e-6f)
                    continue;
                const Point along = (b - a) / step;
                const float s = std::clamp(dot(boat.position - a, along), 0.f, step);
                const float error = distance(boat.position, a + s * along);
                if (error < best)
                {
                    best = error;
                    station = length + s;
                }
                const float from = dot(a - zone.center, path.outgoing);
                const float to = dot(b - zone.center, path.outgoing);
                if (from < plane && to >= plane)
                    exit = length + step * (plane - from) / (to - from);
                length += step;
            }
            if (exit > 0.f)
            {
                state.clear = (std::max(0.f, exit - station) + best) / speed;
                // Do not extend a batch when the actual hull has strayed
                // outside the corridor represented by the sampled turn.
                state.onTrack = best <= edge;
            }
        }

        // Budget one crossing plus time to restart or turn. Use cruise
        // rather than measured speed so stopping cannot extend a grant.
        float idleBudget(const Zone& zone, size_t id, float range) const
        {
            const auto& boat = contacts[id];
            if (!predictive || boat.cruise <= 0.f)
                return 4.f;
            const float gap = std::max(0.f, range - zone.radius - boat.radius);
            const float speed = std::max(minimumApproach, boat.cruise - length(current));
            return std::clamp(2.f + (2.f * zone.radius + gap) / speed, 2.5f, 4.5f);
        }

        void schedule(Zone& zone, float dt, bool shared)
        {
            const auto range = [&](size_t id) { return distance(contacts[id].position, zone.center); };
            const auto inside = [&](size_t id) { return range(id) <= zone.radius + contacts[id].radius; };
            unsigned occupied = 0;
            size_t occupant = 0;
            bool blocked = false;
            for (size_t i = 0; i < contacts.size(); ++i)
            {
                if (contacts[i].visible && inside(i))
                {
                    occupant = i;
                    ++occupied;
                    blocked |= !zone.granted(i);
                }
            }
            simultaneous += occupied > 1;
            uncoordinated += occupied > 1 && blocked;

            // A successor can withdraw or replan before crossing. Keep
            // the next pass exclusive until an actual exit or an empty queue.
            const auto issue = [&](size_t id)
            {
                const auto& boat = contacts[id];
                const float remaining = range(id);
                const float along = dot(boat.position - zone.center, boat.request->outgoing);
                zone.grants.push_back({id, *boat.request, boat.radius, remaining, 0.f,
                                       idleBudget(zone, id, remaining), false, along <= zone.radius + boat.radius});
                ++states[id].grants;
                if (lookahead)
                    reserveNext(id, !occupied || canReserve(id));
            };

            // An unannounced occupant stops further entries. A grant
            // already inside remains valid until the hull has cleared.
            for (auto& grant : zone.grants)
            {
                const float remaining = range(grant.id);
                if (inside(grant.id) || remaining + .005f < grant.best)
                {
                    grant.best = remaining;
                    grant.idle = 0.f;
                    grant.timeout = idleBudget(zone, grant.id, remaining);
                    grant.extended = false;
                }
                else
                {
                    grant.idle += dt;
                    // One bounded extension for a moving vessel executing
                    // an avoidance manoeuvre. Oscillation cannot renew it.
                    const auto& boat = contacts[grant.id];
                    if (predictive && !blocked && !grant.extended && grant.idle >= grant.timeout &&
                        boat.maneuvering && boat.speed > minimumApproach && zone.line.size() > 1)
                    {
                        grant.timeout = std::min(5.5f, grant.timeout + 1.5f);
                        grant.extended = true;
                        ++extensions;
                    }
                }
            }
            // If all tickets were compatible and stalled together, retain
            // the oldest grant. Rotating the whole queue would change nothing.
            if (predictive && !blocked && zone.line.size() > 1 && zone.grants.size() == zone.line.size() &&
                std::all_of(zone.grants.begin(), zone.grants.end(), [](const Grant& g) { return g.idle >= g.timeout; }))
            {
                for (auto& grant : zone.grants)
                    if (grant.id == zone.line.front())
                    {
                        grant.best = range(grant.id);
                        grant.idle = 0.f;
                        grant.timeout = idleBudget(zone, grant.id, grant.best);
                        grant.extended = false;
                    }
            }
            std::erase_if(zone.grants, [&](const Grant& grant)
            {
                if (inside(grant.id))
                    return false;
                if (!blocked && grant.idle >= grant.timeout && zone.line.size() > 1)
                {
                    const auto it = std::find(zone.line.begin(), zone.line.end(), grant.id);
                    std::rotate(it, it + 1, zone.line.end());
                    ++expired;
                    if (predictive && !zone.recovering)
                    {
                        zone.recovering = true;
                        ++handoffs;
                    }
                }
                else if (!blocked)
                    return false;
                if (lookahead)
                    cancelled += unsigned(std::erase_if(slots, [&](const Slot& slot)
                    {
                        return slot.id == grant.id && slot.source == zone.center;
                    }));
                ++releases;
                return true;
            });

            const auto compatible = [&](const Contact& boat)
            {
                return std::all_of(zone.grants.begin(), zone.grants.end(), [&](const Grant& other)
                {
                    return boat.request->compatible(other.movement, boat.radius, other.radius);
                });
            };
            if (zone.grants.empty())
            {
                for (size_t id : zone.line)
                {
                    if (occupied && (occupied > 1 || id != occupant))
                        continue;
                    const auto& boat = contacts[id];
                    if (!compatible(boat) || (lookahead && !occupied && !canReserve(id)))
                        continue;
                    issue(id);
                    if (!shared || occupied || zone.recovering)
                        break;
                }
                if (!zone.grants.empty())
                {
                    ++batches;
                    zone.parallel = zone.grants.size() > 1;
                    parallel += zone.parallel;
                    maxBatch = std::max(maxBatch, unsigned(zone.grants.size()));
                }
            }

            // A late arrival may join a compatible batch only at the
            // head of the queue. Never let a newcomer bypass an older
            // conflicting movement or extend a stalled grant.
            float freeIn = 0.f;
            // Drain the stalled batch, or let just the FIFO successor
            // through. Do not immediately re-admit a compatible loser.
            if (predictive && !blocked && !zone.recovering && !zone.grants.empty())
            {
                for (const auto& grant : zone.grants)
                {
                    if (states[grant.id].clear < 0.f || grant.idle > .5f)
                    {
                        freeIn = -1.f;
                        break;
                    }
                    freeIn = std::max(freeIn, states[grant.id].clear);
                }
                for (size_t id : zone.line)
                {
                    if (zone.granted(id))
                        continue;
                    const auto& boat = contacts[id];
                    const auto& state = states[id];
                    if ((lookahead && !canReserve(id)) || freeIn < 0.f || !state.onTrack || state.entry > freeIn || !compatible(boat) ||
                        std::any_of(zone.grants.begin(), zone.grants.end(),
                                    [&](const Grant& grant) { return !states[grant.id].onTrack; }))
                        break;
                    if (zone.grants.size() == 1 && !zone.parallel)
                    {
                        ++parallel;
                        zone.parallel = true;
                    }
                    issue(id);
                    ++joined;
                    maxBatch = std::max(maxBatch, unsigned(zone.grants.size()));
                    freeIn = std::max(freeIn, state.clear);
                }
            }

            int waiting = 0;
            for (size_t id : zone.line)
            {
                auto& state = states[id];
                state.recovering = zone.recovering;
                const bool queued = state.waiting();
                // Do not brake an intruder in the conflict area.
                state.rank = zone.granted(id) ? 0 : inside(id) ? -1 : ++waiting;
                if (predictive)
                    state.measureStop(contacts[id].speed, dt);
                state.queueAge = state.waiting() ? state.queueAge + dt : 0.f;
                longestWait = std::max(longestWait, state.queueAge);
                const bool deferred = lookahead && state.waiting() && !canReserve(id);
                deferrals += deferred && !state.deferred;
                state.deferred = deferred;
                const bool moving = state.approaching;
                state.approaching = false;
                if (!queued || !state.waiting())
                    state.staged = false;
                if (state.waiting())
                {
                    // Start the next approach while the last holder exits.
                    // Keep the ticket queued until an actual grant. Brake
                    // once at the hold line, even if the ETA was optimistic.
                    // On short approaches (less than a junction diameter
                    // left before the boundary), keep the normal stop.
                    const auto& boat = contacts[id];
                    const float gap = range(id) - zone.radius - boat.radius;
                    // Aim just short of the boundary, with the same clearance
                    // as the exit plane and a quarter second for the throttle.
                    // Avoid starting a long crawl on a distant forecast.
                    // Ground speed already includes current. Only budget for
                    // inward drift during the controller's reaction interval.
                    const Point inward = (zone.center - boat.position) / std::max(range(id), 1e-6f);
                    const float drift = greenWave ? std::max(0.f, dot(current, inward)) : 0.f;
                    const float available = gap - drift * .25f;
                    const float target = greenWave && freeIn > 0.f ? (available - .025f) / (freeIn + .25f) : 0.f;
                    const bool canStart = !state.staged && gap >= 2.f * zone.radius &&
                                          (freeIn + .1f < state.entry || (greenWave && target >= .6f * boat.cruise));
                    if (predictive && state.rank == 1 && !deferred && !blocked && freeIn > 0.f && state.clear >= 0.f &&
                        available > boat.braking && (moving || canStart))
                    {
                        state.approaching = state.staged = true;
                        approaches += !moving;
                        state.approachSeconds += dt;
                        if (greenWave)
                        {
                            state.speedLimit = std::min(boat.cruise, std::max(minimumApproach + drift, target));
                            if (state.speedLimit < boat.cruise)
                                state.pacedSeconds += dt;
                        }
                    }
                    state.waits += !queued;
                    state.seconds += dt;
                    peak = std::max(peak, unsigned(state.rank));
                }
            }
        }

        struct Totals
        {
            float queue{}, rolling{}, paced{}, stopped{};
            unsigned stops{};
        };

        Totals totals() const
        {
            Totals result;
            for (const auto& state : states)
            {
                result.queue += state.seconds;
                result.rolling += state.approachSeconds;
                result.paced += state.pacedSeconds;
                result.stopped += state.stoppedSeconds;
                result.stops += state.stops;
            }
            return result;
        }

        void report() const
        {
            std::printf("glTF junctions | peak %u | releases %u | expired %u | simultaneous %u\n",
                        peak, releases, expired, simultaneous);
            std::printf("glTF scheduling | batches %u | parallel %u | largest %u | uncoordinated %u\n",
                        batches, parallel, maxBatch, uncoordinated);
            if (predictive)
            {
                const auto [queue, rolling, paced, stopped, stops] = totals();
                std::printf("glTF throughput | passages %u | perMinute %.3f | longestWait %.3f\n",
                            passages, passagesPerMinute(), longestWait);
                std::printf("glTF predictive | joined %u | approaches %u | queued %.3f | rolling %.3f | held %.3f\n",
                            joined, approaches, queue, rolling, queue - rolling);
                std::printf("glTF wave | enabled %d | paced %.3f | stops %u | stopped %.3f\n",
                            int(greenWave), paced, stops, stopped);
                if (lookahead)
                    std::printf("glTF lookahead | booked %u | promoted %u | cancelled %u | expired %u | active %zu | deferred %u\n",
                                booked, promoted, cancelled, timedOut, slots.size(), deferrals);
                if (adaptive)
                    std::printf("glTF adaptive | local %u | reserved %u\n", localPasses, booked);
                std::printf("glTF recovery | extended %u | handoffs %u | cleared %u\n", extensions, handoffs, cleared);
                if (greenWave)
                    std::printf("glTF currentGuard | guards %u | reentries %u | flow %.4f %.4f\n",
                                guards, reentries, current.x, current.y);
            }
            for (size_t i = 0; i < states.size(); ++i)
            {
                const auto& state = states[i];
                if (state.grants || state.waits)
                    std::printf("glTF reservation | hull %zu | grants %u | waits %u | seconds %.3f | rank %d\n",
                                i + 1, state.grants, state.waits, state.seconds, state.rank);
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
