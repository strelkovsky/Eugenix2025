#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <tuple>
#include <vector>

#include <glm/glm.hpp>

namespace Eugenix::Render::Utils
{
    // A closed, consistently wound manifold is required by the shadow-volume
    // algorithm. Match positions exactly so vertices split at normal/UV seams
    // share an edge without changing the original render vertices.
    inline std::vector<uint32_t> BuildTriangleAdjacency(
        const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& triangles)
    {
        if (triangles.empty() || triangles.size() % 3 != 0)
            throw std::invalid_argument("Expected a non-empty triangle index list");

        using Position = std::tuple<float, float, float>;
        std::map<Position, uint32_t> positionIds;
        std::vector<uint32_t> canonical;
        canonical.reserve(positions.size());
        for (const auto& p : positions)
        {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                throw std::invalid_argument("Vertex position must be finite");
            const auto [it, inserted] = positionIds.emplace(Position{p.x, p.y, p.z},
                                                             static_cast<uint32_t>(positionIds.size()));
            canonical.push_back(it->second);
        }

        struct EdgeUse { uint32_t from, to, opposite; size_t face; };
        using Edge = std::pair<uint32_t, uint32_t>;
        std::map<Edge, std::vector<EdgeUse>> edges;
        const auto key = [](uint32_t a, uint32_t b) -> Edge {
            return a < b ? Edge{a, b} : Edge{b, a};
        };

        for (size_t face = 0; face < triangles.size() / 3; ++face)
        {
            const std::array<uint32_t, 3> t = {
                triangles[face * 3], triangles[face * 3 + 1], triangles[face * 3 + 2] };
            for (auto index : t)
                if (index >= positions.size()) throw std::out_of_range("Triangle index out of range");
            const auto a = canonical[t[0]], b = canonical[t[1]], c = canonical[t[2]];
            if (a == b || b == c || c == a ||
                glm::dot(glm::cross(positions[t[1]] - positions[t[0]], positions[t[2]] - positions[t[0]]),
                         glm::cross(positions[t[1]] - positions[t[0]], positions[t[2]] - positions[t[0]])) == 0.0f)
                throw std::invalid_argument("Degenerate triangle in adjacency mesh");
            for (size_t i = 0; i < 3; ++i)
            {
                const auto from = canonical[t[i]], to = canonical[t[(i + 1) % 3]];
                edges[key(from, to)].push_back({from, to, t[(i + 2) % 3], face});
            }
        }

        for (const auto& [edge, uses] : edges)
            if (uses.size() != 2 || uses[0].from != uses[1].to || uses[0].to != uses[1].from)
                throw std::invalid_argument("Adjacency requires a closed, consistently wound two-manifold mesh");

        std::vector<uint32_t> result;
        result.reserve(triangles.size() * 2);
        for (size_t face = 0; face < triangles.size() / 3; ++face)
            for (size_t i = 0; i < 3; ++i)
            {
                const auto vertex = triangles[face * 3 + i];
                const auto next = triangles[face * 3 + (i + 1) % 3];
                const auto& uses = edges.at(key(canonical[vertex], canonical[next]));
                result.push_back(vertex);
                result.push_back(uses[uses[0].face == face ? 1 : 0].opposite);
            }
        return result;
    }
}
