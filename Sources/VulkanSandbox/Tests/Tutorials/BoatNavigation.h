#pragma once

#include "BoatNetwork.h"
#include "BoatHybridPath.h"
#include "BoatRoute.h"
#include "Buoyancy.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Both chart caches must notice recycled streaming slots, even if the
    // radar is hidden or the number of loaded pages has not changed.
    struct LakePages
    {
        struct Page
        {
            std::weak_ptr<HeightField> field;
            vec3 origin{};
        };
        std::vector<Page> pages;

        bool update(const InstancedScene& scene)
        {
            bool dirty = pages.size() != scene.pages.size();
            pages.resize(scene.pages.size());
            for (size_t i = 0; i < pages.size(); ++i)
            {
                const auto& page = scene.pages[i];
                const vec3 translation(scene.pendingWorld(page.node)[3]);
                dirty |= pages[i].field.lock() != page.field || pages[i].origin != translation;
                pages[i] = {page.field, translation};
            }
            return dirty;
        }
    };

    struct BoatNavigation
    {
        BoatNavigationGrid grid;
        BoatHybridPath hybrid;
        size_t cursor{};
        unsigned shifts{}, asternFrames{};
        vec2 origin{};
        std::vector<vec2> bends;
        size_t next{};
        unsigned builds{}, plans{}, expanded{}, detours{}, failures{};
        bool blocked{};
        BoatChannel::Passage passage;
        BoatNetwork::Path sailing;
        unsigned journeys{}, disconnected{};
        unsigned curves{}, rejected{};
        float minimum{}, peakCurvature{};
        std::vector<int> lastLinks;
        unsigned forward{}, returning{}, crossings{}, narrow{};

        void reportChannel(size_t hull) const
        {
            if (curves || minimum > 0.f)
                std::printf("glTF radius | hull %zu | minimum %.5f | curves %u | rejected %u | peak %.5f\n",
                            hull + 1, minimum, curves, rejected, peakCurvature);
            if (journeys || disconnected)
            {
                std::printf("glTF network | hull %zu | plans %u | blocked %u | links", hull + 1, journeys, disconnected);
                for (int id : lastLinks)
                    std::printf(" %d", id);
                std::printf("\n");
            }
            if (forward || returning || crossings || narrow)
                std::printf("glTF channel | hull %zu | forward %u | return %u | cross %u | narrow %u\n",
                            hull + 1, forward, returning, crossings, narrow);
        }

        bool hasPlan() const { return !blocked && waypoint != BoatRoute::capacity; }
        vec2 destination() const { return goal; }

        bool detour() const { return next < bends.size(); }
        const BoatRoute& guidance() const { return guide; }

        bool current(const BoatRoute& route) const
        {
            return route.pending() && route.next == waypoint && route.points[route.next] == goal;
        }

        void reset()
        {
            waypoint = BoatRoute::capacity;
            blocked = false;
            passage = {};
            sailing = {};
            hybrid.samples.clear();
            cursor = 0;
            bends.clear();
            next = 0;
        }

        void prepare(const InstancedScene& scene, const Buoyancy::Body& hull)
        {
            const float radius = length(hull.extent);
            const bool changed = layout.update(scene) || keel != hull.keel || clearance != radius;
            if (changed)
            {
                if (layout.pages.empty())
                    return;
                vec2 low(layout.pages.front().origin.x, layout.pages.front().origin.z), high = low;
                for (const auto& page : layout.pages)
                {
                    const vec2 center(page.origin.x, page.origin.z);
                    low = glm::min(low, center);
                    high = glm::max(high, center);
                }
                keel = hull.keel;
                clearance = radius;
                grid.build(low - HeightField::extent, high + HeightField::extent, 1.f / HeightField::scale,
                           clearance, [&](vec2 p)
                {
                    const auto floor = scene.lakeBed(p);
                    return floor && *floor < keel;
                });
                ++builds;
                dirty = true;
            }
        }

        // The real itinerary advances only from the actual hull position.
        // Steer on a separate window of bends so A* never consumes a user slot.
        const BoatRoute* follow(const InstancedScene& scene, const Buoyancy::Body& hull,
                                const BoatRoute& route, float dt, bool useHybrid, float speed, float arrival,
                                float dockHeading, const BoatChannel& channel, const BoatNetwork& network)
        {
            if (!route.pending())
            {
                reset();
                return &route;
            }

            const auto target = route.points[route.next];
            prepare(scene, hull);
            if (layout.pages.empty())
                return nullptr;
            bool replan = dirty || !current(route);
            check -= dt;
            if (useHybrid)
            {
                passage = {};
                sailing = {};
                if (!replan && check <= 0.f && !hybrid.samples.empty())
                {
                    check = .4f;
                    replan = distance(route.position, hybrid.samples[cursor].pose.center) > .25f;
                }
                if (replan || speed != cruise || arrival != tolerance || hybrid.dockHeading != dockHeading)
                {
                    dirty = false;
                    goal = target;
                    waypoint = route.next;
                    cursor = 0;
                    check = .4f;
                    cruise = speed;
                    tolerance = arrival;
                    const auto box = hull.footprint();
                    const float surge = dot(hull.speed - scene.interaction.current, -Hulls::perpendicular(box.right));
                    origin = route.position;
                    ++plans;
                    blocked = !hybrid.find(grid, box, goal, speed, arrival, surge, dockHeading);
                    expanded += hybrid.expanded;
                    shifts += hybrid.switches;
                    if (blocked)
                        ++failures;
                }
                return blocked ? nullptr : &route;
            }

            if (network.enabled && sailing.minimum != BoatFairwayCurve::radius(network.turnRadius, speed))
                replan = true;

            // Traffic can push the hull off the planned leg. Recheck sight to
            // the next bend without rebuilding the field or planning each frame.
            if (!replan && check <= 0.f)
            {
                check = .25f;
                const auto at = grid.cell(route.position);
                if (grid.open(at))
                {
                    // A bend is guidance, not a mandatory arrival circle.
                    // After a wide turn, steer to the farthest visible bend
                    // instead of circling back to a point already abeam.
                    const bool freeRoute = passage.mode == BoatChannel::Outside && sailing.links.empty();
                    for (size_t i = bends.size(); freeRoute && i > next; --i)
                        if (grid.visible(at, grid.cell(i == bends.size() ? goal : bends[i])))
                        {
                            next = i;
                            break;
                        }
                    const auto aim = grid.cell(detour() ? bends[next] : goal);
                    replan = !grid.visible(at, aim);
                }
            }
            if (replan)
            {
                const bool departing = dirty && current(route);
                dirty = false;
                goal = target;
                waypoint = route.next;
                next = 0;
                check = .25f;
                origin = route.position;
                ++plans;
                if (network.enabled)
                {
                    passage = {};
                    blocked = !network.find(grid, route.position, goal, hull.footprint().half.x,
                                            departing, bends, sailing, expanded, speed);
                    if (minimum != sailing.minimum)
                    {
                        minimum = sailing.minimum;
                        curves = rejected = 0;
                        peakCurvature = 0.f;
                    }
                    curves += sailing.curves;
                    rejected += sailing.rejected;
                    peakCurvature = std::max(peakCurvature, sailing.peakCurvature);
                    ++journeys;
                    disconnected += blocked;
                    lastLinks = sailing.links;
                }
                else
                {
                    sailing = {};
                    passage = channel.plan(route.position, goal, hull.footprint().half.x);
                    blocked = !passage.find(grid, route.position, goal, departing, bends, expanded);
                }
                forward += passage.mode == BoatChannel::Forward;
                returning += passage.mode == BoatChannel::Return;
                crossings += passage.mode == BoatChannel::Crossing;
                narrow += passage.mode == BoatChannel::TooNarrow;
                if (blocked)
                    ++failures;
                else if (detour())
                    ++detours;
            }
            if (blocked)
                return nullptr;

            const float reach = passage.mode == BoatChannel::Outside ? .16f : .085f;
            while (detour())
            {
                const bool onLane = next >= sailing.first && next < sailing.end;
                const bool nearBend = distance(route.position, bends[next]) <= reach;
                if (!nearBend && !passage.passed(bends[next], route.position) &&
                    !sailing.passed(bends, next, route.position))
                    break;
                if (!nearBend || onLane)
                {
                    // Do not skip a bend into shallow water, even inside the lookahead radius.
                    const auto aim = next + 1 < bends.size() ? bends[next + 1] : goal;
                    if (!grid.visible(grid.cell(route.position), grid.cell(aim)))
                        break;
                }
                ++next;
            }
            const bool turns = network.steers() && !sailing.links.empty();
            if (!detour() && !turns)
                return &route;

            guide.clear();
            // Keep a short prefix for cross-track projection, including in
            // avoidance forecasts. These points are never steering targets.
            const bool adaptive = turns && network.pursuit;
            const size_t start = adaptive ? next - std::min<size_t>(next, 8) : next;
            if (adaptive && !start)
                guide.add(origin);
            for (size_t i = start; i < next; ++i)
                guide.add(bends[i]);
            const size_t prefix = guide.count;
            for (size_t i = next; i < bends.size() && guide.count < BoatRoute::capacity; ++i)
                guide.add(bends[i]);
            for (size_t i = route.next; i < route.count && guide.count < BoatRoute::capacity; ++i)
                guide.add(route.points[i]);
            if (turns)
            {
                guide.pursuit = adaptive;
                if (adaptive && next >= sailing.first && next < sailing.end)
                    guide.turnRadius = sailing.minimum;
                guide.next = prefix;
                const size_t target = prefix + bends.size() - next;
                const size_t end = std::min(guide.count, target + 1);
                const auto at = grid.cell(route.position);
                guide.preview = prefix + 1;
                while (guide.preview < end && grid.visible(at, grid.cell(guide.points[guide.preview])))
                    ++guide.preview;
                guide.terminal = adaptive && guide.preview > target;
            }
            guide.advance(route.boat, route.position, 0.f);
            return &guide;
        }

      private:
        LakePages layout;
        bool dirty{};
        float keel{}, clearance{}, check{}, cruise{}, tolerance{};
        vec2 goal{};
        size_t waypoint = BoatRoute::capacity;
        BoatRoute guide;
    };
} // namespace Eugenix::Vulkan::Tutorial
