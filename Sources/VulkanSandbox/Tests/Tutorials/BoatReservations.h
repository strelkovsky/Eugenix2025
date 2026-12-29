#pragma once

#include "BoatNetwork.h"
#include <cstdio>
#include <optional>

namespace Eugenix::Vulkan::Tutorial
{
    // One exclusive grant per junction. All controllers read the same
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
        struct Zone
        {
            Point center{};
            float radius{};
            std::vector<size_t> line;
            int owner = -1;
            float best{}, idle{};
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
        }

        void resolve(float dt)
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
                if (zone.owner >= 0 && (zone.line.empty() || zone.line.front() != size_t(zone.owner)))
                {
                    zone.owner = -1;
                    ++releases;
                }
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
            {
                const auto range = [&](size_t id) { return distance(contacts[id].position, zone.center); };
                unsigned inside = 0;
                int occupant = -1;
                for (size_t i = 0; i < contacts.size(); ++i)
                {
                    if (contacts[i].visible && range(i) <= zone.radius + contacts[i].radius)
                    {
                        occupant = int(i);
                        ++inside;
                    }
                }
                simultaneous += inside > 1;

                if (zone.owner >= 0)
                {
                    const float remaining = range(zone.owner);
                    const bool entered = remaining <= zone.radius + contacts[zone.owner].radius;
                    if (entered || remaining + .005f < zone.best)
                    {
                        zone.best = remaining;
                        zone.idle = 0.f;
                    }
                    else
                        zone.idle += dt;
                    // Rotate a stalled approach, never evict a hull inside.
                    if (!entered && (inside || (zone.idle >= 4.f && zone.line.size() > 1)))
                    {
                        if (!inside)
                        {
                            std::rotate(zone.line.begin(), zone.line.begin() + 1, zone.line.end());
                            ++expired;
                        }
                        zone.owner = -1;
                        ++releases;
                    }
                }
                if (zone.owner < 0)
                {
                    // A vessel already committed must clear the intersection.
                    // An uncontrolled occupant blocks entry without taking a ticket.
                    auto candidate = zone.line.begin();
                    if (inside)
                        candidate = std::find(zone.line.begin(), zone.line.end(), size_t(occupant));
                    if (inside <= 1 && candidate != zone.line.end())
                    {
                        std::rotate(zone.line.begin(), candidate, candidate + 1);
                        zone.owner = int(zone.line.front());
                        zone.best = range(zone.owner);
                        zone.idle = 0.f;
                        ++states[zone.owner].grants;
                    }
                }
                int rank = zone.owner < 0 ? 1 : 0;
                for (size_t id : zone.line)
                {
                    auto& state = states[id];
                    const bool queued = state.waiting();
                    state.rank = rank++;
                    // Never park an intruder in the conflict area. Leave
                    // already overlapping approaches to local avoidance.
                    if (inside > 1 && state.waiting() && range(id) <= zone.radius + contacts[id].radius)
                        state.rank = -1;
                    if (state.waiting())
                    {
                        state.waits += !queued;
                        state.seconds += dt;
                        peak = std::max(peak, unsigned(state.rank));
                    }
                }
            }
        }

        void report() const
        {
            std::printf("glTF junctions | peak %u | releases %u | expired %u | simultaneous %u\n",
                        peak, releases, expired, simultaneous);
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
