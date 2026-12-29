#pragma once

#include "BoatDrive.h"
#include "BoatNavigationGrid.h"
#include <cstdint>
#include <unordered_map>

namespace Eugenix::Vulkan::Tutorial
{
    // Continuous poses, discrete search keys. The heading is represented
    // by the hull's starboard axis, just like the buoyancy solver.
    struct BoatHybridPath
    {
        using Point = glm::vec2;
        struct Pose
        {
            Point center, right;
        };
        struct Sample
        {
            Pose pose;
            int gear; // Direction of travel INTO this sample.
            float length;
        };

        std::vector<Sample> samples;
        Point goal{};
        float radius{};
        float dockHeading = -1.f;
        Point dockRight{};
        bool docking() const { return dockHeading >= 0.f; }

        static Point headingAxis(float degrees)
        {
            return Hulls::turn({1, 0}, glm::radians(degrees));
        }

        float headingError(Point right) const
        {
            return std::atan2(dot(dockRight, Hulls::perpendicular(right)), dot(right, dockRight));
        }
        unsigned revision{}, expanded{}, switches{};
        bool limited{};

        static float turnRadius(float speed)
        {
            // Reserve steering authority for tracking errors and yaw lag.
            return 1.25f * std::max(1.f / Hulls::Drive::steering, speed / Hulls::Drive::maxYaw);
        }

        // Cover the oriented box with four overlapping discs. The occupancy
        // field already accounts for rounding a disc centre to a grid cell.
        static bool fits(const BoatNavigationGrid& grid, Pose pose, Point half)
        {
            const float slice = .25f * half.y;
            const float margin = std::hypot(half.x, slice) + .035f;
            const auto offset = Hulls::perpendicular(pose.right) * slice;
            for (float i : {-3.f, -1.f, 1.f, 3.f})
                if (!grid.room(pose.center + i * offset, margin))
                    return false;
            return true;
        }

        // Connect a search pose to the exact berth in dock coordinates.
        // x runs along the approach, y is the lateral offset. The cubic
        // matches both tangents. Its linear second derivative bounds the
        // curvature everywhere, including between collision samples.
        bool approach(const BoatNavigationGrid& grid, Pose from, Point half,
                      std::vector<Sample>& tail) const
        {
            const Point delta = goal - from.center;
            const Point bow = -Hulls::perpendicular(dockRight);
            const float along = dot(delta, bow);
            const float run = std::abs(along);
            const float cosine = dot(from.right, dockRight);
            if (run < .01f || run > 1.f || cosine < .87f)
                return false;

            const int gear = along > 0.f ? 1 : -1;
            const float offset = -dot(delta, dockRight);
            const float slope = gear * dot(from.right, Hulls::perpendicular(dockRight)) / cosine;
            const float a = 2.f * offset + run * slope;
            const float b = -3.f * offset - 2.f * run * slope;
            if (std::max(std::abs(2.f * b), std::abs(6.f * a + 2.f * b)) * radius > run * run)
                return false;

            tail.clear();
            const int steps = int(std::ceil(run / (.4f * grid.spacing)));
            Point previous = from.center;
            float length = 0.f;
            for (int i = 1; i <= steps; ++i)
            {
                const float t = float(i) / steps;
                const float y = ((a * t + b) * t + run * slope) * t + offset;
                const float dy = (3.f * a * t + 2.f * b) * t / run + slope;
                const Pose pose{goal - bow * (along * (1.f - t)) + dockRight * y,
                                normalize(dockRight - bow * (gear * dy))};
                if (!fits(grid, pose, half))
                    return false;
                length += distance(previous, pose.center);
                tail.push_back({pose, gear, length});
                previous = pose.center;
            }
            return true;
        }

        bool find(const BoatNavigationGrid& grid, Hulls::Box start, Point target,
                  float speed, float arrival, float surge, float headingDegrees = -1.f)
        {
            samples.clear();
            ++revision;
            expanded = switches = 0;
            limited = false;
            goal = target;
            dockHeading = headingDegrees;
            dockRight = headingAxis(dockHeading);
            radius = turnRadius(speed);
            const Pose initial{start.center, start.right};
            if (!fits(grid, initial, start.half) || !grid.connected(start.center, target))
                return false;

            if (docking() && !fits(grid, {goal, dockRight}, start.half))
                return false;

            constexpr int headings = 32;
            constexpr float bin = 6.28318530718f / headings;
            const float length = 2.f * bin * radius;
            const int divisions = int(std::ceil(length / (.5f * grid.spacing)));
            const float step = length / divisions;
            const float tolerance = std::min(arrival * .75f, .045f);
            // Precompute the rigid transform for each signed motion primitive.
            struct Motion
            {
                Point rotation;
                int gear, steer;
            };
            std::vector<Motion> motions;
            for (int gear : {1, -1})
                for (int steer : {0, 1, -1, 2, -2})
                    motions.push_back({Hulls::turn({1, 0}, gear * steer * bin / divisions), gear, steer});

            const auto move = [&](Pose& pose, Motion m)
            {
                if (m.steer == 0)
                    pose.center -= Hulls::perpendicular(pose.right) * (m.gear * step);
                else
                {
                    const auto right = pose.right * m.rotation.x + Hulls::perpendicular(pose.right) * m.rotation.y;
                    pose.center += (pose.right - right) * (2.f * radius / m.steer);
                    pose.right = right;
                }
            };

            struct Node
            {
                Pose pose;
                float cost;
                int heading, parent, motion, count;
                uint64_t key;
            };
            struct Entry
            {
                float estimate;
                int id;
                bool operator<(Entry b) const
                {
                    return estimate != b.estimate ? estimate > b.estimate : id > b.id;
                }
            };
            const auto key = [&](Point center, int heading, int gear)
            {
                const auto p = grid.cell(center);
                const uint64_t cell = uint64_t(p.y) * grid.size.x + p.x;
                return (cell * headings + heading) * 2 + (gear < 0);
            };
            // Store immutable parents even when a cheaper pose replaces a
            // search key. Break ties deterministically for replay.
            std::vector<Node> nodes;
            std::unordered_map<uint64_t, int> best;
            std::priority_queue<Entry> queue;
            const int initialGear = std::abs(surge) < .02f ? 0 : surge > 0.f ? 1 : -1;
            const auto root = key(start.center, 0, initialGear);
            nodes.push_back({initial, 0.f, 0, -1, -1, 0, root});
            queue.push({0.f, 0});
            best[root] = 0;
            std::vector<Sample> tail;
            int finish = -1;
            constexpr unsigned maxExpanded = 24000;
            while (!queue.empty())
            {
                const int id = queue.top().id;
                queue.pop();
                const Node node = nodes[id];
                if (best[node.key] != id)
                    continue;
                const bool close = distance(node.pose.center, target) <= tolerance;
                const bool aligned = id == 0 && close && std::abs(headingError(initial.right)) < glm::radians(4.f);
                if (docking() ? aligned || approach(grid, node.pose, start.half, tail) : close)
                {
                    finish = id;
                    break;
                }
                if (expanded >= maxExpanded)
                {
                    limited = true;
                    break;
                }
                ++expanded;
                const int previous = node.parent < 0 ? initialGear : motions[node.motion].gear;
                for (int i = 0; i < int(motions.size()); ++i)
                {
                    const Motion m = motions[i];
                    Pose pose = node.pose;
                    bool clear = true;
                    int count = 0;
                    for (; count < divisions; ++count)
                    {
                        move(pose, m);
                        if (!fits(grid, pose, start.half))
                        {
                            clear = false;
                            break;
                        }
                        if (!docking() && distance(pose.center, target) <= tolerance)
                        {
                            ++count;
                            break;
                        }
                    }
                    if (!clear)
                        continue;
                    const float remaining = distance(pose.center, target);
                    const float penalty = previous && m.gear != previous ? .3f : 0.f;
                    const float cost = node.cost + penalty + count * step *
                                       (1.f + .18f * (m.gear < 0) + .035f * std::abs(m.steer));
                    const int heading = (node.heading + headings + m.gear * m.steer) % headings;
                    const auto k = !docking() && remaining <= tolerance ? UINT64_MAX : key(pose.center, heading, m.gear);
                    const auto it = best.find(k);
                    if (it != best.end() && nodes[it->second].cost <= cost)
                        continue;
                    const int child = int(nodes.size());
                    best[k] = child;
                    nodes.push_back({pose, cost, heading, id, i, count, k});
                    const float estimate = docking() ? std::max(remaining, radius * std::abs(headingError(pose.right)))
                                                     : remaining;
                    queue.push({cost + 1.2f * estimate, child});
                }
            }
            if (finish < 0)
                return false;

            std::vector<int> chain;
            for (int id = finish; nodes[id].parent >= 0; id = nodes[id].parent)
                chain.push_back(id);
            Pose pose = initial;
            samples.push_back({initial, 0, 0.f});
            for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            {
                const Node& n = nodes[*it];
                const Motion m = motions[n.motion];
                if (samples.back().gear && samples.back().gear != m.gear)
                    ++switches;
                for (int i = 0; i < n.count; ++i)
                {
                    move(pose, m);
                    samples.push_back({pose, m.gear, samples.back().length + step});
                }
            }
            if (!tail.empty())
            {
                if (samples.back().gear && samples.back().gear != tail.front().gear)
                    ++switches;
                const float prefix = samples.back().length;
                for (const auto& s : tail)
                    samples.push_back({s.pose, s.gear, prefix + s.length});
            }
            return true;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
