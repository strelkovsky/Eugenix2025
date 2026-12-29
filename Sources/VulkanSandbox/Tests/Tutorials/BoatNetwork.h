#pragma once

#include "BoatChannel.h"
#include <array>

namespace Eugenix::Vulkan::Tutorial
{
    // A link is a quadratic Bezier centreline with two lanes. Only shared
    // endpoints are junctions. An incidental geometric crossing is not a turn.
    struct BoatNetwork
    {
        using Point = glm::vec2;
        static constexpr size_t capacity = 24;
        struct Link
        {
            BoatChannel channel;
            Point control{};

            bool valid() const
            {
                if (!channel.valid() || !(glm::length(control) <= 10000.f))
                    return false;
                // The inner offset must not fold over at the tightest bend.
                const Point u = control - channel.a, v = channel.b - control - u;
                const float t = std::clamp(-dot(u, v) / std::max(dot(v, v), 1e-8f), 0.f, 1.f);
                const float speed = glm::length(u + t * v);
                return speed > .01f && 4.f * speed * speed * speed > channel.width * std::abs(u.x * v.y - u.y * v.x);
            }

            Point tangent(float t) const
            {
                return normalize(glm::mix(control - channel.a, channel.b - control, t));
            }

            Point at(float t, float side = 0.f) const
            {
                const Point p = glm::mix(channel.a, control, t), q = glm::mix(control, channel.b, t);
                const auto d = tangent(t);
                return glm::mix(p, q, t) + side * Point(-d.y, d.x);
            }

            int samples() const
            {
                const float bound = 2.f * std::max(distance(channel.a, control), distance(channel.b, control));
                return std::clamp(int(std::ceil(bound / .1f)), 6, 256);
            }
        };

        bool enabled{}, turnControl{};
        std::vector<Link> links;

        void demo()
        {
            links = {
                {{true, {0, .38f}, {0, -.38f}, .4f, .04f}, {0, 0}},
                {{true, {0, -.38f}, {.86f, -1.38f}, .4f, .04f}, {0, -1.22f}},
                {{true, {0, -.38f}, {-.86f, -1.38f}, .4f, .04f}, {0, -1.22f}},
                {{true, {0, .38f}, {-.86f, 1.38f}, .4f, .04f}, {0, 1.22f}},
            };
        }

        void intersection()
        {
            links.clear();
            for (Point arm : {Point(0, 1.35f), Point(0, -1.35f), Point(1.35f, 0), Point(-1.35f, 0)})
                links.push_back({{true, {0, 0}, arm, .26f, .02f}, arm * .5f});
        }

        struct Junction
        {
            Point center{}, outgoing{};
            float radius{};
            size_t exit{};
            int incomingLink{}, outgoingLink{};
            // Last approach segment, the four actual steering segments
            // of the turn, and the first segment on the exit lane.
            std::array<Point, 7> track{};

            bool sameMovement(const Junction& other) const
            {
                return center == other.center && incomingLink == other.incomingLink &&
                       outgoingLink == other.outgoingLink && track == other.track;
            }

            static float segmentDistance(Point p, Point a, Point b)
            {
                const Point d = b - a;
                const float t = std::clamp(dot(p - a, d) / std::max(dot(d, d), 1e-12f), 0.f, 1.f);
                return distance(p, a + t * d);
            }

            // Reject incomplete tracks on very short links. Do not infer
            // clearance from headings when the actual connector is unknown.
            bool covers(float hull) const
            {
                return incomingLink && outgoingLink && distance(track.front(), center) > radius + hull &&
                       distance(track.back(), center) > radius + hull;
            }

            bool compatible(const Junction& other, float hull, float otherHull) const
            {
                if (!covers(hull) || !other.covers(otherHull) ||
                    incomingLink == other.incomingLink || outgoingLink == other.outgoingLink)
                    return false;

                const float clearance = hull + otherHull + .01f;
                const auto side = [](Point a, Point b, Point p)
                {
                    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
                };
                for (size_t i = 1; i < track.size(); ++i)
                    for (size_t j = 1; j < other.track.size(); ++j)
                    {
                        const Point a = track[i - 1], b = track[i];
                        const Point c = other.track[j - 1], d = other.track[j];
                        // Interior crossings can be far from all endpoints.
                        if (side(a, b, c) * side(a, b, d) < 0.f && side(c, d, a) * side(c, d, b) < 0.f)
                            return false;
                        if (segmentDistance(a, c, d) <= clearance || segmentDistance(b, c, d) <= clearance ||
                            segmentDistance(c, a, b) <= clearance || segmentDistance(d, a, b) <= clearance)
                            return false;
                    }
                return true;
            }
        };

        struct Path
        {
            size_t first{}, end{};
            std::vector<Junction> junctions;
            size_t cleared{};
            std::vector<int> links; // Signed, one-based indices in sailing order.

            const Junction* approach(size_t next, Point hull, float radius, float cruise)
            {
                while (cleared < junctions.size())
                {
                    const auto& gate = junctions[cleared];
                    const Point offset = hull - gate.center;
                    const float boundary = gate.radius + radius;
                    if (next >= gate.exit && dot(offset, gate.outgoing) > boundary + .025f)
                    {
                        ++cleared;
                        continue;
                    }
                    // Request before the braking point, including room for
                    // the bow and a margin for the fixed-step controller.
                    return glm::length(offset) <= boundary + .055f + .85f * cruise ? &gate : nullptr;
                }
                return nullptr;
            }

            bool passed(const std::vector<Point>& points, size_t i, Point hull) const
            {
                if (i < first || i >= end)
                    return false;
                const Point direction = i + 1 < end ? points[i + 1] - points[i] : points[i] - points[i - 1];
                return dot(hull - points[i], direction) >= 0.f;
            }
        };

      private:
        struct Lane
        {
            int id{};
            size_t from{}, to{};
            std::vector<Point> points, approach;
            float length{}, cost = std::numeric_limits<float>::max();
            int parent = -1;
            bool visited{};
        };

        // Trim both ends at a junction, then join the two right-hand
        // tracks with a cubic tangent to the incoming and outgoing lanes.
        static std::array<Point, 4> turn(const Lane& in, const Lane& out)
        {
            const auto& a = in.points;
            const auto& b = out.points;
            const Point p = a.back(), q = b.front();
            const float handle = distance(p, q) * .35f;
            const Point u = p + handle * normalize(p - a[a.size() - 2]);
            const Point v = q - handle * normalize(b[1] - q);
            std::array<Point, 4> join;
            for (size_t i = 0; i < join.size(); ++i)
            {
                const float t = float(i + 1) / float(join.size()), s = 1.f - t;
                join[i] = p * (s * s * s) + u * (3.f * s * s * t) + v * (3.f * s * t * t) + q * (t * t * t);
            }
            return join;
        }

        // Attach positions to the nearest centreline sample. Split only
        // the two selected links, leaving the shared chart untouched.
        struct Anchor
        {
            size_t link{}, node{};
            int sample{};
            float range = std::numeric_limits<float>::max();
        };

        Anchor nearest(Point p) const
        {
            Anchor best;
            for (size_t i = 0; i < links.size(); ++i)
            {
                const auto& link = links[i];
                const int count = link.samples();
                for (int j = 0; j <= count; ++j)
                {
                    const float range = distance(p, link.at(float(j) / count));
                    if (range < best.range)
                        best = {i, 0, j, range};
                }
            }
            return best;
        }

      public:
        bool find(BoatNavigationGrid& grid, Point start, Point goal, float beamRadius, bool departing,
                  std::vector<Point>& bends, Path& path, unsigned& expanded) const
        {
            bends.clear();
            path = {};
            if (links.empty() || links.size() > capacity)
                return false;
            for (const auto& link : links)
                if (!link.valid())
                    return false;

            std::vector<Point> nodes;
            const auto node = [&](Point p) -> size_t
            {
                const auto it = std::find(nodes.begin(), nodes.end(), p);
                if (it != nodes.end())
                    return size_t(it - nodes.begin());
                nodes.push_back(p);
                return nodes.size() - 1;
            };
            for (const auto& link : links)
            {
                node(link.channel.a);
                node(link.channel.b);
            }
            auto source = nearest(start), target = nearest(goal);
            const auto attach = [&](Anchor& anchor, size_t temporary)
            {
                const auto& link = links[anchor.link];
                anchor.node = anchor.sample == 0 ? node(link.channel.a) :
                              anchor.sample == link.samples() ? node(link.channel.b) : temporary;
            };
            attach(source, nodes.size());
            attach(target, nodes.size() + 1);
            if (source.node == target.node || (source.link == target.link && source.sample == target.sample))
                return BoatChannel::Passage{}.find(grid, start, goal, departing, bends, expanded);

            const auto visible = [&](Point a, Point b) { return grid.visible(grid.cell(a), grid.cell(b)); };
            std::vector<Lane> lanes;
            lanes.reserve(2 * links.size() + 4);
            for (size_t i = 0; i < links.size(); ++i)
            {
                const auto& link = links[i];
                const auto& channel = link.channel;
                if (.5f * (channel.width - channel.gap) < 2.f * beamRadius + .03f)
                    continue;
                const int count = link.samples();
                std::vector<std::pair<int, size_t>> cuts{{0, node(channel.a)}, {count, node(channel.b)}};
                for (const auto& anchor : {source, target})
                    if (anchor.link == i && anchor.sample > 0 && anchor.sample < count)
                        cuts.emplace_back(anchor.sample, anchor.node);
                std::sort(cuts.begin(), cuts.end());
                for (size_t j = 1; j < cuts.size(); ++j)
                    for (int sign : {1, -1})
                    {
                        const auto [a, from] = cuts[sign > 0 ? j - 1 : j];
                        const auto [b, to] = cuts[sign > 0 ? j : j - 1];
                        if (from == target.node || to == source.node)
                            continue;
                        const float side = sign * std::min(channel.offset(), .5f * channel.width - beamRadius - .015f);
                        Lane lane{sign * int(i + 1), from, to};
                        const int trim = std::min(3, std::abs(b - a) / 3);
                        const int begin = from == source.node ? a : a + sign * trim;
                        const int end = to == target.node ? b : b - sign * trim;
                        lane.points.reserve(std::abs(end - begin) + 1);
                        bool clear = true;
                        for (int k = begin; ; k += sign)
                        {
                            const Point p = link.at(float(k) / count, side);
                            if (!lane.points.empty())
                            {
                                clear = visible(lane.points.back(), p);
                                if (!clear)
                                    break;
                                lane.length += distance(lane.points.back(), p);
                            }
                            lane.points.push_back(p);
                            if (k == end)
                                break;
                        }
                        if (clear)
                            lanes.push_back(std::move(lane));
                    }
            }

            // Dijkstra on directed lanes. Different approaches to a node
            // can have different turn costs or an impassable connector.
            const auto access = [&](Point a, Point b, bool leave, std::vector<Point>& points)
            {
                const bool found = grid.find(a, b, points, leave);
                expanded += grid.expanded;
                if (!found)
                    return std::numeric_limits<float>::max();
                float cost = 0.f;
                for (const Point p : points)
                {
                    cost += distance(a, p);
                    a = p;
                }
                return cost + distance(a, b);
            };
            std::vector<Point> scratch, departure;
            for (auto& lane : lanes)
            {
                if (lane.from != source.node)
                    continue;
                const float cost = access(start, lane.points.front(), departing, lane.approach);
                if (cost < std::numeric_limits<float>::max())
                    lane.cost = cost + lane.length;
            }
            int finish = -1;
            float best = std::numeric_limits<float>::max();
            for (;;)
            {
                int index = -1;
                float cost = best;
                for (int i = 0; i < int(lanes.size()); ++i)
                    if (!lanes[i].visited && lanes[i].cost < cost)
                    {
                        index = i;
                        cost = lanes[i].cost;
                    }
                if (index < 0)
                    break;
                auto& in = lanes[index];
                in.visited = true;
                if (in.to == target.node)
                {
                    const float total = cost + access(in.points.back(), goal, false, scratch);
                    if (total < best)
                    {
                        best = total;
                        finish = index;
                        departure.swap(scratch);
                    }
                    continue;
                }
                for (auto& out : lanes)
                {
                    if (out.visited || out.from != in.to || out.id == -in.id)
                        continue;
                    float total = cost + out.length;
                    Point previous = in.points.back();
                    for (const Point p : turn(in, out))
                    {
                        if (!visible(previous, p))
                        {
                            total = std::numeric_limits<float>::max();
                            break;
                        }
                        total += distance(previous, p);
                        previous = p;
                    }
                    if (total < out.cost)
                    {
                        out.cost = total;
                        out.parent = index;
                    }
                }
            }
            if (finish < 0)
                return false;

            std::vector<int> order;
            for (int i = finish; i >= 0; i = lanes[i].parent)
                order.push_back(i);
            std::reverse(order.begin(), order.end());
            bends = std::move(lanes[order.front()].approach);
            path.first = bends.size();
            for (int index : order)
            {
                const auto& lane = lanes[index];
                path.links.push_back(lane.id);
                if (lane.parent >= 0)
                {
                    const auto join = turn(lanes[lane.parent], lane);
                    bends.insert(bends.end(), join.begin(), join.end() - 1);
                    const auto center = nodes[lane.from];
                    unsigned arms = 0;
                    float radius = 0.f;
                    for (const auto& edge : links)
                        if (edge.channel.a == center || edge.channel.b == center)
                        {
                            ++arms;
                            radius = std::max(radius, .5f * edge.channel.width);
                        }
                    if (arms >= 3)
                    {
                        const auto& in = lanes[lane.parent];
                        const auto& a = in.points;
                        const auto& b = lane.points;
                        path.junctions.push_back({center, normalize(b[1] - b[0]), radius, bends.size(), in.id, lane.id,
                                                  {a[a.size() - 2], a.back(), join[0], join[1], join[2], b[0], b[1]}});
                    }
                }
                bends.insert(bends.end(), lane.points.begin(), lane.points.end());
            }
            // A waypoint abeam of the lane needs room to turn. Following
            // the offset all the way to its end can leave the destination
            // inside the turning circle, especially on the return trip.
            if (departure.empty())
            {
                const auto& last = lanes[finish].points;
                const Point track = normalize(last.back() - last[last.size() - 2]);
                const Point delta = goal - last.back();
                const float along = dot(delta, track);
                const float lateral = glm::length(delta - along * track);
                float lead = std::min(.45f, 2.f * lateral) - std::max(0.f, along);
                for (size_t i = last.size(); i > 2 && lead > 0.f; --i)
                {
                    const float step = distance(last[i - 1], last[i - 2]);
                    if (step > lead || !visible(last[i - 2], goal))
                        break;
                    lead -= step;
                    bends.pop_back();
                }
            }
            path.end = bends.size();
            bends.insert(bends.end(), departure.begin(), departure.end());
            return true;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
