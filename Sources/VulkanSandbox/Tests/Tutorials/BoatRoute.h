#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace Eugenix::Vulkan::Tutorial
{
    // One world-space itinerary for the selected boat. Guidance never writes
    // to the helm. Changing boats must not sweep across the intervening lake.
    struct BoatRoute
    {
        using Point = glm::vec2;
        static constexpr size_t capacity = 32;

        struct Map
        {
            Point center, right, down;
            float pixelsPerUnit;

            Point project(Point world) const
            {
                const Point d = world - center;
                return Point(glm::dot(d, right), glm::dot(d, down)) * pixelsPerUnit;
            }

            Point unproject(Point pixel) const
            {
                return center + (pixel.x * right + pixel.y * down) / pixelsPerUnit;
            }
        };

        std::array<Point, capacity> points{};
        size_t count{}, next{};
        size_t preview{}; // Exclusive end of visible fairway guidance. Zero disables turn control.
        bool pursuit{}, terminal{};
        float turnRadius{};
        int boat = -1;
        Point position{};
        float distance{}, remaining{};

        bool pending() const { return next < count; }

        void clear()
        {
            boat = -1;
            count = next = preview = 0;
            pursuit = terminal = false;
            turnRadius = 0.f;
            distance = remaining = 0.f;
        }

        bool add(Point point, bool replace = false)
        {
            if (replace || !pending())
                clear();
            if (count == capacity)
                return false;
            points[count++] = point;
            return true;
        }

        void undo()
        {
            if (pending() && --count == next)
                clear();
        }

        void advance(int selected, Point current, float radius, bool reserveLast = false)
        {
            Point from = boat == selected ? position : current;
            boat = selected;
            position = current;

            // Intersect the actual travel segment with each arrival circle.
            // Consume only the part after entry when testing the next point.
            while (pending() && !(reserveLast && next + 1 == count))
            {
                const Point offset = points[next] - from;
                if (glm::dot(offset, offset) > radius * radius)
                {
                    const Point travel = current - from;
                    const float length = glm::length(travel);
                    if (length <= 1e-7f)
                        break;
                    const Point direction = travel / length;
                    const float lateral = offset.x * direction.y - offset.y * direction.x;
                    const float along = glm::dot(offset, direction);
                    const float chord = radius * radius - lateral * lateral;
                    if (along <= 0.f || chord < 0.f)
                        break;
                    const float entry = std::max(0.f, along - std::sqrt(chord));
                    if (entry > length)
                        break;
                    from += direction * entry;
                }
                ++next;
            }
            distance = pending() ? glm::distance(current, points[next]) : 0.f;
            remaining = distance;
            for (size_t i = next + 1; i < count; ++i)
                remaining += glm::distance(points[i - 1], points[i]);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
