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
        struct Contact
        {
            bool visible{};
            Point position{};
            float radius{};
            std::optional<BoatNetwork::Junction> request;
        };
        struct Grant
        {
            size_t id{};
            BoatNetwork::Junction movement;
            float radius{}, best{}, idle{};
        };
        struct Zone
        {
            Point center{};
            float radius{};
            std::vector<size_t> line;
            std::vector<Grant> grants;

            bool granted(size_t id) const
            {
                return std::any_of(grants.begin(), grants.end(), [id](const Grant& grant) { return grant.id == id; });
            }
        };
        struct State
        {
            int rank = -1; // 0 is the owner, positive numbers are queue positions.
            unsigned grants{}, waits{};
            float seconds{};
            bool waiting() const { return rank > 0; }
        };

        std::vector<Contact> contacts;
        std::vector<Zone> zones;
        std::vector<State> states;
        unsigned releases{}, expired{}, peak{}, simultaneous{};
        unsigned batches{}, parallel{}, maxBatch{}, uncoordinated{};

        State status(size_t hull) const
        {
            return hull < states.size() ? states[hull] : State{};
        }

        void reset()
        {
            contacts.clear();
            zones.clear();
            states.clear();
            releases = expired = peak = simultaneous = 0;
            batches = parallel = maxBatch = uncoordinated = 0;
        }

        void resolve(float dt, bool shared = false)
        {
            states.resize(contacts.size());
            // Only the next junction can be requested. Remove cancelled
            // routes and disappearing hulls before assigning any new grants.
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
                    }
                    ++releases;
                    return true;
                });
            }
            std::erase_if(zones, [](const Zone& zone) { return zone.line.empty(); });

            // Existing requests retain FIFO order. Simultaneous arrivals
            // are appended in hull order, independent of controller order.
            for (size_t i = 0; i < contacts.size(); ++i)
            {
                const auto& gate = contacts[i].request;
                if (!contacts[i].visible || !gate)
                {
                    states[i].rank = -1;
                    continue;
                }
                auto it = std::find_if(zones.begin(), zones.end(),
                                       [&](const Zone& zone) { return zone.center == gate->center; });
                auto& zone = it == zones.end() ? zones.emplace_back() : *it;
                zone.center = gate->center;
                zone.radius = gate->radius;
                if (std::find(zone.line.begin(), zone.line.end(), i) == zone.line.end())
                    zone.line.push_back(i);
            }

            for (auto& zone : zones)
                schedule(zone, dt, shared);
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

            // An unannounced occupant stops further entries. A grant
            // already inside remains valid until the hull has cleared.
            for (auto& grant : zone.grants)
            {
                const float remaining = range(grant.id);
                if (inside(grant.id) || remaining + .005f < grant.best)
                {
                    grant.best = remaining;
                    grant.idle = 0.f;
                }
                else
                    grant.idle += dt;
            }
            std::erase_if(zone.grants, [&](const Grant& grant)
            {
                if (inside(grant.id))
                    return false;
                if (!blocked && grant.idle >= 4.f && zone.line.size() > 1)
                {
                    const auto it = std::find(zone.line.begin(), zone.line.end(), grant.id);
                    std::rotate(it, it + 1, zone.line.end());
                    ++expired;
                }
                else if (!blocked)
                    return false;
                ++releases;
                return true;
            });

            // A closed batch prevents an endless stream of compatible
            // newcomers from starving the oldest conflicting approach.
            if (zone.grants.empty())
            {
                for (size_t id : zone.line)
                {
                    if (occupied && (occupied > 1 || id != occupant))
                        continue;
                    const auto& boat = contacts[id];
                    const auto& movement = *boat.request;
                    if (std::any_of(zone.grants.begin(), zone.grants.end(), [&](const Grant& other)
                        {
                            return !movement.compatible(other.movement, boat.radius, other.radius);
                        }))
                        continue;
                    zone.grants.push_back({id, movement, boat.radius, range(id)});
                    ++states[id].grants;
                    if (!shared || occupied)
                        break;
                }
                if (!zone.grants.empty())
                {
                    ++batches;
                    parallel += zone.grants.size() > 1;
                    maxBatch = std::max(maxBatch, unsigned(zone.grants.size()));
                }
            }

            int waiting = 0;
            for (size_t id : zone.line)
            {
                auto& state = states[id];
                const bool queued = state.waiting();
                // Do not brake an intruder in the conflict area.
                state.rank = zone.granted(id) ? 0 : inside(id) ? -1 : ++waiting;
                if (state.waiting())
                {
                    state.waits += !queued;
                    state.seconds += dt;
                    peak = std::max(peak, unsigned(state.rank));
                }
            }
        }

        void report() const
        {
            std::printf("glTF junctions | peak %u | releases %u | expired %u | simultaneous %u\n",
                        peak, releases, expired, simultaneous);
            std::printf("glTF scheduling | batches %u | parallel %u | largest %u | uncoordinated %u\n",
                        batches, parallel, maxBatch, uncoordinated);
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
