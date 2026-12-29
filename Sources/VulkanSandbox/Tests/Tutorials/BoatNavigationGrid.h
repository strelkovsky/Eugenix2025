#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // Terrain samples in world XZ. Dynamic vessels belong to the short-range
    // predictor, so traffic never invalidates the static clearance field.
    struct BoatNavigationGrid
    {
        using Cell = glm::ivec2;
        using Point = glm::vec2;
        Cell size{};
        Point origin{};
        float spacing{};
        unsigned expanded{};

        Point world(Cell p) const { return origin + Point(p) * spacing; }
        Cell cell(Point p) const { return Cell(glm::round((p - origin) / spacing)); }
        bool inside(Cell p) const { return p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y; }
        bool open(Cell p) const { return inside(p) && clearance[index(p)] > limit; }

        bool room(Point p, float radius) const
        {
            const Cell at = cell(p);
            return inside(at) && clearance[index(at)] > (radius / spacing + .71f) * 10.8f;
        }

        void build(Point low, Point high, float step, float radius, const auto& deep)
        {
            origin = low;
            spacing = step;
            size = Cell(glm::round((high - low) / spacing)) + 1;
            // Octile distance can exceed Euclidean distance by up to 8%.
            // Reserve half a cell diagonal for rounding world coordinates.
            limit = int(std::ceil((radius / spacing + .71f) * 10.8f));
            clearance.resize(size.x * size.y);
            for (int y = 0; y < size.y; ++y)
                for (int x = 0; x < size.x; ++x)
                {
                    const Cell p(x, y);
                    clearance[index(p)] = deep(world(p)) ? 10 * std::min({x + 1, y + 1, size.x - x, size.y - y}) : 0;
                }

            // Two chamfer sweeps dilate dry/unknown samples without scanning
            // the entire hull disc at every vertex.
            for (int sign : {1, -1})
                for (int j = 0; j < size.y; ++j)
                    for (int i = 0; i < size.x; ++i)
                    {
                        const Cell p = sign > 0 ? Cell(i, j) : size - Cell(i + 1, j + 1);
                        int& cost = clearance[index(p)];
                        for (const Cell d : {Cell(-1, 0), Cell(-1, -1), Cell(0, -1), Cell(1, -1)})
                        {
                            const Cell q = p + d * sign;
                            if (inside(q))
                                cost = std::min(cost, clearance[index(q)] + (d.x && d.y ? 14 : 10));
                        }
                    }
        }

        // Test the supercover of a grid segment. Crossing exactly through a
        // corner requires both adjacent cardinal cells to be navigable.
        bool visible(Cell a, Cell b) const
        {
            if (!open(a) || !open(b))
                return false;
            const Cell delta = glm::abs(b - a), step = glm::sign(b - a);
            int x = 1, y = 1;
            while (a != b)
            {
                const int decision = x * delta.y - y * delta.x;
                if (decision == 0 && !diagonal(a, step))
                    return false;
                if (decision <= 0)
                {
                    a.x += step.x;
                    x += 2;
                }
                if (decision >= 0)
                {
                    a.y += step.y;
                    y += 2;
                }
                if (!open(a))
                    return false;
            }
            return true;
        }

        // Cheap necessary condition for a curved path. Flood from the goal
        // so an enclosed pool is rejected quickly. Ignore hull size and allow
        // diagonal contact here. Only the motion planner may accept a route.
        bool connected(Point from, Point to) const
        {
            const Cell start = cell(from), end = cell(to);
            if (!inside(start) || !inside(end) || !clearance[index(start)] || !clearance[index(end)])
                return false;
            if (visible(start, end))
                return true;

            std::vector<unsigned char> seen(clearance.size());
            std::vector<Cell> pending{end};
            seen[index(end)] = 1;
            for (size_t i = 0; i < pending.size(); ++i)
            {
                const Cell p = pending[i];
                if (p == start)
                    return true;
                for (int y = -1; y <= 1; ++y)
                    for (int x = -1; x <= 1; ++x)
                    {
                        const Cell q = p + Cell(x, y);
                        if (!inside(q))
                            continue;
                        const int id = index(q);
                        if (clearance[id] && !seen[id])
                        {
                            seen[id] = 1;
                            pending.push_back(q);
                        }
                    }
            }
            return false;
        }

        // Return only intermediate bends. The caller retains the exact user
        // waypoint, including its world position and arrival radius.
        bool find(Point from, Point to, std::vector<Point>& bends, bool departing = false)
        {
            bends.clear();
            expanded = 0;
            const Cell start = cell(from), end = cell(to);
            if (!inside(start) || !open(end) || (!open(start) && (!departing || !clearance[index(start)])))
                return false;
            if (visible(start, end))
                return true;

            struct Entry
            {
                int id, cost, estimate;
                bool operator<(const Entry& b) const
                {
                    if (estimate != b.estimate)
                        return estimate > b.estimate;
                    return cost != b.cost ? cost < b.cost : id > b.id;
                }
            };
            const auto heuristic = [&](Cell p)
            {
                const Cell d = glm::abs(end - p);
                return 10 * std::max(d.x, d.y) + 4 * std::min(d.x, d.y);
            };
            std::priority_queue<Entry> frontier;
            const int first = index(start), last = index(end);
            std::vector<int> costs(clearance.size(), std::numeric_limits<int>::max());
            std::vector<int> parent(clearance.size(), -1);
            costs[first] = 0;
            frontier.push({first, 0, heuristic(start)});
            while (!frontier.empty())
            {
                const Entry node = frontier.top();
                frontier.pop();
                if (node.cost != costs[node.id])
                    continue;
                ++expanded;
                if (node.id == last)
                    break;
                const Cell p = coords(node.id);
                for (int y = -1; y <= 1; ++y)
                    for (int x = -1; x <= 1; ++x)
                    {
                        const Cell d(x, y), q = p + d;
                        if ((!x && !y) || !inside(q))
                            continue;
                        const int id = index(q);
                        if (open(p))
                        {
                            if (!open(q) || (x && y && !diagonal(p, d)))
                                continue;
                        }
                        // A streaming refresh can catch a navigable hull
                        // inside the conservative turning margin. Permit
                        // only cardinal steps toward strictly deeper room.
                        else if ((x && y) || clearance[id] <= clearance[node.id])
                            continue;
                        const int cost = node.cost + (x && y ? 14 : 10);
                        if (cost >= costs[id])
                            continue;
                        costs[id] = cost;
                        parent[id] = node.id;
                        frontier.push({id, cost, cost + heuristic(q)});
                    }
            }
            if (parent[last] < 0)
                return false;

            // Pull the path taut using exactly the same corner and depth rules.
            Cell anchor = end;
            for (int at = last; at != first; at = parent[at])
            {
                if (!visible(anchor, coords(parent[at])))
                {
                    anchor = coords(at);
                    bends.push_back(world(anchor));
                }
            }
            std::reverse(bends.begin(), bends.end());
            return true;
        }

      private:
        std::vector<int> clearance;
        int limit{};

        int index(Cell p) const { return p.y * size.x + p.x; }
        Cell coords(int id) const { return {id % size.x, id / size.x}; }
        bool diagonal(Cell p, Cell d) const
        {
            return open(p + Cell(d.x, 0)) && open(p + Cell(0, d.y));
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
