#pragma once

#include "BoatChannel.h"
#include "BoatFairwayCurve.h"
#include "BoatTurnPlan.h"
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

            // Radius of a quadratic Bezier at maximum curvature,
            // adjusted for the signed offset of this direction's lane.
            float tightest(float a, float b, float side) const
            {
                const Point u = control - channel.a, v = channel.b - control - u;
                const float area = BoatFairwayCurve::cross(u, v);
                if (std::abs(area) < 1e-10f)
                    return std::numeric_limits<float>::max();
                const float t = std::clamp(-dot(u, v) / dot(v, v), std::min(a, b), std::max(a, b));
                const float speed = glm::length(u + t * v);
                return 2.f * speed * speed * speed / std::abs(area) - (area > 0.f ? side : -side);
            }

            int samples() const
            {
                const float bound = 2.f * std::max(distance(channel.a, control), distance(channel.b, control));
                return std::clamp(int(std::ceil(bound / .1f)), 6, 256);
            }
        };

        bool enabled{}, turnControl{}, pursuit{};
        float turnRadius{};
        bool steers() const { return pursuit || turnControl || turnRadius > 0.f; }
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

        void corridor()
        {
            const Point west(-.24f, 0), east(.24f, 0);
            links.clear();
            const auto connect = [&](Point a, Point b)
            {
                links.push_back({{true, a, b, .26f, .02f}, .5f * (a + b)});
            };
            connect({-1.35f, 0}, west);
            connect(west, east);
            connect(east, {1.35f, 0});
            for (Point center : {west, east})
                for (float end : {-1.35f, 1.35f})
                    connect(center, {center.x, end});
        }

        struct Junction
        {
            Point center{}, outgoing{};
            float radius{};
            size_t exit{};
            int incomingLink{}, outgoingLink{};
            // Approach, selected connector and exit. Kept inline because
            // reservations copy these snapshots each physics substep.
            std::array<Point, BoatFairwayCurve::segments + 3> track{};
            size_t count{};

            bool sameMovement(const Junction& other) const
            {
                return center == other.center && incomingLink == other.incomingLink &&
                       outgoingLink == other.outgoingLink && count == other.count &&
                       std::equal(track.begin(), track.begin() + count, other.track.begin());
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
                return incomingLink && outgoingLink && count >= 2 &&
                       distance(track.front(), center) > radius + hull && distance(track[count - 1], center) > radius + hull;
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
                for (size_t i = 1; i < count; ++i)
                    for (size_t j = 1; j < other.count; ++j)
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
            unsigned rejected{}, curves{};
            float minimum{}, peakCurvature{};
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
            std::vector<Point> points, approach, join;
            Point enter{}, leave{};
            float length{}, cost = std::numeric_limits<float>::max();
            int parent = -1;
            bool visited{};
        };

        // Store the exact connector selected by the search. Conflict
        // tests and steering must see the same samples and the same cut.
        static bool connect(const Lane& in, const Lane& out, float minimum, const auto& visible,
                            std::vector<Point>& join, float& length)
        {
            const auto& a = in.points;
            const auto& b = out.points;
            const Point p = a.back(), q = b.front();
            const float span = distance(p, q);
            if (minimum > 0.f && span < 1e-5f)
                return false;

            const auto sample = [&](const BoatFairwayCurve& curve, size_t count)
            {
                join.clear();
                length = 0.f;
                Point previous = p;
                for (size_t i = 1; i <= count; ++i)
                {
                    const Point point = curve.at(float(i) / float(count));
                    if (!visible(previous, point))
                        return false;
                    length += distance(previous, point);
                    join.push_back(point);
                    previous = point;
                }
                return true;
            };
            if (minimum <= 0.f)
            {
                const float handle = span * .35f;
                return sample({p, p + handle * normalize(p - a[a.size() - 2]),
                               q - handle * normalize(b[1] - q), q}, 4);
            }

            const Point axis = (q - p) / span;
            const auto fit = [&](Point enter, Point leave)
            {
                // Start with the circular-arc cubic, then try shorter and
                // longer tangents for unequal offsets and curved approaches.
                const float half = std::sqrt(std::max(0.f, .5f * (1.f + dot(enter, leave))));
                const float base = 2.f * span / (3.f * (1.f + half));
                for (float scale : {1.f, .9f, 1.1f, .8f, 1.2f})
                {
                    const Point u = enter * (base * scale), v = leave * (base * scale);
                    const BoatFairwayCurve local{{}, u, q - p - v, q - p};
                    if (local.fits(minimum) && sample({p, p + u, q - v, q}, BoatFairwayCurve::segments))
                        return true;
                }
                return false;
            };
            if (fit(in.leave, out.enter))
                return true;

            // At a terminal anchor inside the setback there is no adjacent
            // lane segment to match. Keep the anchor fixed and mirror the
            // opposite tangent about the chord. Never relax an interior join.
            const auto mirror = [&](Point t) { return 2.f * dot(t, axis) * axis - t; };
            // A hull may restart partway through the bend. Require a
            // forward tangent and room for the radius across the chord.
            if (span < minimum)
                return false;
            return (a.size() == 1 && dot(in.leave, mirror(out.enter)) > 0.f &&
                    fit(mirror(out.enter), out.enter)) ||
                   (b.size() == 1 && dot(out.enter, mirror(in.leave)) > 0.f &&
                    fit(in.leave, mirror(in.leave)));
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
                  std::vector<Point>& bends, Path& path, unsigned& expanded, float cruise = 0.f) const
        {
            bends.clear();
            path = {};
            const float minimum = path.minimum = BoatFairwayCurve::radius(turnRadius, cruise);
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
                        int trim = std::min(3, std::abs(b - a) / 3);
                        if (minimum > 0.f)
                        {
                            const bool terminal = from == source.node || to == target.node;
                            const int budget = terminal ? std::abs(b - a) : (std::abs(b - a) - 1) / 2;
                            const float spacing = distance(channel.a, channel.b) / count;
                            trim = std::min(budget, int(std::ceil((minimum + std::abs(side) + .01f) / spacing)));
                        }
                        const int begin = from == source.node ? a : a + sign * trim;
                        const int end = to == target.node ? b : b - sign * trim;
                        if (minimum > 0.f)
                        {
                            const float t0 = float(begin) / count, t1 = float(end) / count;
                            if (begin != end && link.tightest(t0, t1, side) < minimum)
                            {
                                ++path.rejected;
                                continue;
                            }
                            lane.enter = float(sign) * link.tangent(t0);
                            lane.leave = float(sign) * link.tangent(t1);
                        }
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
            std::vector<Point> scratch, departure, connector;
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
                    float length = 0.f;
                    if (!connect(in, out, minimum, visible, connector, length))
                    {
                        if (minimum > 0.f)
                            ++path.rejected;
                        continue;
                    }
                    const float total = cost + out.length + length;
                    if (total < out.cost)
                    {
                        out.cost = total;
                        out.parent = index;
                        out.join = connector;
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
                    const auto& join = lane.join;
                    ++path.curves;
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
                        const Point direction = minimum > 0.f ? lane.enter : normalize(b[1] - b[0]);
                        // A wide arc may end well beyond the conflict area.
                        // Release once past its midpoint AND outside the zone.
                        const size_t exit = bends.size() - (minimum > 0.f ? join.size() / 2 : 0);
                        Junction gate{center, direction, radius, exit, in.id, lane.id};
                        if (a.size() > 1)
                            gate.track[gate.count++] = a[a.size() - 2];
                        gate.track[gate.count++] = a.back();
                        for (Point point : join)
                            gate.track[gate.count++] = point;
                        if (b.size() > 1)
                            gate.track[gate.count++] = b[1];
                        path.junctions.push_back(gate);
                    }
                }
                bends.insert(bends.end(), lane.points.begin(), lane.points.end());
            }
            // A waypoint abeam of the lane needs room to turn. Following
            // the offset all the way to its end can leave the destination
            // inside the turning circle, especially on the return trip.
            if (departure.empty() && lanes[finish].points.size() >= 2)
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
            for (size_t i = path.first + 2; i < path.end; ++i)
                path.peakCurvature = std::max(path.peakCurvature, BoatTurnPlan::bend(bends[i - 2], bends[i - 1], bends[i]));
            bends.insert(bends.end(), departure.begin(), departure.end());
            return true;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
