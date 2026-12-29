#pragma once

#include "BoatNavigationGrid.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One finite fairway in world XZ. A nonzero central strip separates
    // opposing lanes. The sign of travel determines the starboard side.
    struct BoatChannel
    {
        using Point = glm::vec2;
        bool enabled{};
        Point a{0.f, 1.f}, b{0.f, -1.f};
        float width = .64f, gap = .08f;

        bool valid() const
        {
            return glm::length(a) <= 10000.f && glm::length(b) <= 10000.f &&
                   glm::distance(a, b) >= .4f && width >= .2f && width <= 10.f &&
                   gap >= 0.f && gap <= width - .16f;
        }

        Point axis() const { return glm::normalize(b - a); }
        Point right() const
        {
            const auto d = axis();
            return {-d.y, d.x};
        }
        float offset() const { return gap > 0.f ? .25f * (width + gap) : .32f * width; }

        enum Mode { Outside, Forward, Return, Crossing, TooNarrow };
        struct Passage
        {
            Mode mode{};
            Point entry{}, exit{};
            const char* label() const
            {
                switch (mode)
                {
                case Forward: return "LANE A>B";
                case Return: return "LANE B>A";
                case Crossing: return "CROSS";
                case TooNarrow: return "TOO NARROW";
                default: return "FREE";
                }
            }

            // A lateral current may carry the hull past a gate without
            // entering its arrival circle. Never turn back across the lane.
            bool passed(Point gate, Point position) const
            {
                return mode != Outside && (gate == entry || gate == exit) &&
                       dot(position - gate, exit - entry) >= 0.f;
            }

            // Keep the crossing or lane segment straight. If the chart
            // cannot certify it, do not silently route through the divider.
            bool find(BoatNavigationGrid& grid, Point start, Point goal, bool departing,
                      std::vector<Point>& bends, unsigned& expanded) const
            {
                if (mode == Outside)
                {
                    const bool found = grid.find(start, goal, bends, departing);
                    expanded += grid.expanded;
                    return found;
                }
                bends.clear();
                if (mode == TooNarrow || !grid.visible(grid.cell(entry), grid.cell(exit)))
                    return false;
                const bool approach = grid.find(start, entry, bends, departing);
                expanded += grid.expanded;
                if (!approach)
                    return false;
                std::vector<Point> departure;
                const bool clear = grid.find(exit, goal, departure);
                expanded += grid.expanded;
                if (!clear)
                {
                    bends.clear();
                    return false;
                }
                bends.push_back(entry);
                bends.push_back(exit);
                bends.insert(bends.end(), departure.begin(), departure.end());
                return true;
            }
        };

        Passage plan(Point from, Point to, float beamRadius) const
        {
            if (!enabled || !valid())
                return {};
            const auto d = axis(), n = right();
            const float length = glm::distance(a, b), half = .5f * width;
            const float s = dot(from - a, d), t = dot(to - a, d);
            const float x = dot(from - a, n), y = dot(to - a, n);
            if ((x > half && y > half) || (x < -half && y < -half))
                return {};

            // A side-to-side trip crosses on a normal to the lane, with
            // room to turn before entry and after clearing the far edge.
            if (std::min(x, y) <= -half && std::max(x, y) >= half)
            {
                const float along = s + (t - s) * x / (x - y);
                if (along < 0.f || along > length)
                    return {};
                const Point center = a + d * along;
                const float room = half + std::max(.14f, 2.f * beamRadius);
                return {Crossing, center + n * std::clamp(x, -room, room),
                                  center + n * std::clamp(y, -room, room)};
            }

            const float sign = t > s ? 1.f : -1.f;
            const float begin = std::clamp(s, 0.f, length);
            const float end = std::clamp(t, 0.f, length);
            const float span = sign * (end - begin);
            if (span < .32f)
                return {};

            // Ignore a leg that only passes the extension of the channel.
            const float first = x + (y - x) * ((begin - s) / (t - s));
            const float last = x + (y - x) * ((end - s) / (t - s));
            if (std::min(first, last) > half || std::max(first, last) < -half)
                return {};

            // TSS uses the lane centre. In a narrow channel keep towards
            // the starboard edge while allowing for the hull's beam.
            if (half - .5f * gap < 2.f * beamRadius + .03f)
                return {TooNarrow};
            const float lane = sign * std::min(offset(), half - beamRadius - .015f);
            const auto lead = [&](float side, float runway)
            {
                // Aim for a shallow (~18 degree) merge where space permits.
                return std::clamp(3.f * std::abs(side - lane) - runway, 0.f, .32f * span);
            };
            const float enter = begin + sign * lead(x, std::abs(s - begin));
            const float leave = end - sign * lead(y, std::abs(t - end));
            return {sign > 0.f ? Forward : Return, a + d * enter + n * lane, a + d * leave + n * lane};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
