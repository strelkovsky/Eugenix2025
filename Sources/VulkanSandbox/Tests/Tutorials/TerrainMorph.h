#pragma once

#include "HeightField.h"

namespace Eugenix::Vulkan::Tutorial
{
    // A vertex-only morph on the fine grid would miss intersections of fan edges
    // with its diagonals. Build their common triangulation once for all chunks.
    class TerrainMorph
    {
        static constexpr uint32_t side = HeightField::chunkSide;
        static constexpr uint32_t pitch = side + 1;
        using Triangle = std::array<uint32_t, 3>;
        using Polygon = std::vector<glm::dvec2>;

        struct Sample
        {
            Triangle triangle;
            vec3 weights;
        };
        struct Point
        {
            vec2 offset;
            std::array<Sample, 3> samples;
        };
        std::vector<Point> points;
        std::vector<uint32_t> indices;

        static glm::dvec2 grid(uint32_t i)
        {
            return {i % pitch, i / pitch};
        }

        static double area(glm::dvec2 a, glm::dvec2 b, glm::dvec2 c)
        {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        }

        // All triangles wind clockwise in XZ. Intersect the input polygon with
        // the three inner half-planes, retaining exact grid vertices on the rim.
        static Polygon clip(Polygon polygon, const Triangle& triangle)
        {
            Polygon next;
            for (int i = 0; i < 3 && polygon.size() >= 3; ++i)
            {
                const auto a = grid(triangle[i]), b = grid(triangle[(i + 1) % 3]);
                next.clear();
                auto p = polygon.back();
                double d = area(a, b, p);
                for (auto q : polygon)
                {
                    const double e = area(a, b, q);
                    if (d * e < 0)
                        next.push_back(p + (q - p) * (d / (d - e)));
                    if (e <= 0)
                        next.push_back(q);
                    p = q;
                    d = e;
                }
                polygon.swap(next);
            }
            return polygon;
        }

    public:
        TerrainMorph(const Geometry::MeshData& mesh, const HeightField::Chunk& chunk)
        {
            // In cell units the only non-integral crossings are halves and thirds
            // (unit diagonals against fan spokes of slope 1, 2 or 1/2).
            constexpr uint32_t resolution = 6, width = side * resolution + 1;
            std::vector<uint32_t> lookup(width * width, UINT32_MAX);
            std::array<Triangle, 3> triangles{};
            const auto vertex = [&](glm::dvec2 position)
            {
                const auto key = glm::uvec2(glm::round(position * double(resolution)));
                auto& index = lookup[key.y * width + key.x];
                if (index != UINT32_MAX)
                    return index;

                const auto p = glm::dvec2(key) / double(resolution);
                Point point{vec2(p), {}};
                for (size_t i = 0; i < 3; ++i)
                {
                    const auto& t = triangles[i];
                    const auto a = grid(t[0]), b = grid(t[1]), c = grid(t[2]);
                    const auto weights = glm::dvec3(area(p, b, c), area(a, p, c), area(a, b, p)) / area(a, b, c);
                    point.samples[i] = {t, vec3(weights)};
                }
                index = uint32_t(points.size());
                points.push_back(point);
                return index;
            };

            // A fine triangle lies within one quad on each coarser level.
            // Bin fan triangles by their first vertex (the quad centre).
            std::array<std::vector<Triangle>, pitch * pitch> fans;
            for (const auto& level : chunk)
                for (size_t i = 0; i < level.indices.size(); i += 3)
                {
                    const auto* t = level.indices.data() + i;
                    fans[t[0]].push_back({t[0], t[1], t[2]});
                }
            for (size_t i = 0; i < mesh.indices.size(); i += 3)
            {
                const auto* t = mesh.indices.data() + i;
                triangles[0] = {t[0], t[1], t[2]};
                const Polygon fine{grid(t[0]), grid(t[1]), grid(t[2])};
                const auto cell = uint32_t(i / 6);
                const auto center = [cell](uint32_t step)
                {
                    const auto x = (cell % side) / step * step + step / 2;
                    const auto z = (cell / side) / step * step + step / 2;
                    return z * pitch + x;
                };
                for (const auto& mid : fans[center(2)])
                {
                    const auto part = clip(fine, mid);
                    if (part.size() < 3)
                        continue;
                    triangles[1] = mid;
                    for (const auto& low : fans[center(4)])
                    {
                        const auto polygon = clip(part, low);
                        triangles[2] = low;
                        for (size_t j = 2; j < polygon.size(); ++j)
                            if (area(polygon[0], polygon[j - 1], polygon[j]) < -1e-8)
                                indices.insert(indices.end(), {vertex(polygon[0]), vertex(polygon[j - 1]),
                                                               vertex(polygon[j])});
                    }
                }
            }
        }

        // Transition-only vertices reuse the textured layout. UV stores the two
        // coarse heights, and each normal component holds one RGB8 normal as an
        // exactly representable integer. Stable draws retain full precision.
        uint32_t append(Geometry::MeshData& data, const Geometry::MeshData& mesh) const
        {
            if (indices.empty() || indices.size() > UINT32_MAX - data.indices.size() ||
                points.size() > UINT32_MAX - data.vertices.size())
                return 0;
            const auto base = uint32_t(data.vertices.size());
            const auto origin = mesh.vertices.front().position;
            for (const auto& point : points)
            {
                vec3 heights(0), normals(0);
                for (int i = 0; i < 3; ++i)
                {
                    const auto& [triangle, weights] = point.samples[i];
                    vec3 n(0);
                    for (int j = 0; j < 3; ++j)
                    {
                        const auto& v = mesh.vertices[triangle[j]];
                        heights[i] += v.position.y * weights[j];
                        n += v.normal * weights[j];
                    }
                    const auto rgb = glm::uvec3(round(clamp(n, vec3(-1), vec3(1)) * 127.f) + 127.f);
                    normals[i] = float(rgb.x | (rgb.y << 8) | (rgb.z << 16));
                }
                const auto p = vec2(origin.x, origin.z) + point.offset / HeightField::scale;
                data.vertices.push_back({{p.x, heights.x, p.y}, normals, {heights.y, heights.z}, {}});
            }
            for (auto index : indices)
                data.indices.push_back(base + index);
            return uint32_t(indices.size());
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
