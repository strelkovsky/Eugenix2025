#pragma once
#include "Engine/Math/Frustum.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace Eugenix::Debug
{
    namespace Color
    {
        inline const glm::vec3 Red{1, .26f, .25f}, Green{.24f, .94f, .57f}, Blue{.26f, .58f, 1};
        inline const glm::vec3 Yellow{1, .82f, .24f}, Cyan{.18f, .89f, 1}, White{1, 1, 1};
    } // namespace Color

    // World-space line list. The caller chooses a depth policy for each group of shapes.
    class DrawList
    {
        using Vec = glm::vec3;
        using Matrix = glm::mat4;
        using Corners = std::array<Vec, 8>;

      public:
        enum class Depth
        {
            Tested,
            Overlay
        };
        struct Vertex
        {
            Vec position, color;
        };

        void SetDepth(Depth mode)
        {
            depth = mode;
        }

        std::span<const Vertex> Vertices(Depth mode) const
        {
            return mode == Depth::Tested ? tested : overlay;
        }

        size_t LineCount() const
        {
            return (tested.size() + overlay.size()) / 2;
        }

        void Clear()
        {
            tested.clear();
            overlay.clear();
            depth = Depth::Tested;
        }

        void Line(Vec a, Vec b, Vec color)
        {
            auto& batch = depth == Depth::Tested ? tested : overlay;
            batch.push_back({a, color});
            batch.push_back({b, color});
        }

        void Arrow(Vec from, Vec to, Vec color)
        {
            const float length = glm::length(to - from);
            if (!(length > epsilon))
                return;
            Line(from, to, color);
            const Vec axis = (to - from) / length;
            const Vec u = perpendicular(axis), v = glm::cross(axis, u);
            const float head = glm::min(length * .25f, .2f);
            const Vec base = to - head * axis;
            for (Vec side : {u, -u, v, -v})
                Line(to, base + side * (head * .4f), color);
        }

        // x and y are half-edges, so rectangles can lie in any plane.
        void Rectangle(Vec center, Vec x, Vec y, Vec color)
        {
            Line(center - x - y, center + x - y, color);
            Line(center + x - y, center + x + y, color);
            Line(center + x + y, center - x + y, color);
            Line(center - x + y, center - x - y, color);
        }

        void Circle(Vec center, Vec normal, float radius, Vec color)
        {
            if (!(radius > 0) || glm::dot(normal, normal) < epsilon * epsilon)
                return;
            const Vec n = glm::normalize(normal);
            const Vec x = perpendicular(n);
            arc(center, x, glm::cross(n, x), radius, segments, color);
        }

        void Sphere(Vec center, float radius, Vec color)
        {
            Circle(center, {1, 0, 0}, radius, color);
            Circle(center, {0, 1, 0}, radius, color);
            Circle(center, {0, 0, 1}, radius, color);
        }

        // a and b are hemisphere centers. Coincident centers give a sphere.
        void Capsule(Vec a, Vec b, float radius, Vec color)
        {
            if (!(radius > 0))
                return;
            if (glm::length(b - a) < epsilon)
            {
                Sphere(a, radius, color);
                return;
            }
            const Vec axis = glm::normalize(b - a);
            const Vec u = perpendicular(axis);
            Circle(a, axis, radius, color);
            Circle(b, axis, radius, color);
            for (Vec side : {u, glm::cross(axis, u)})
            {
                Line(a + radius * side, b + radius * side, color);
                Line(a - radius * side, b - radius * side, color);
                arc(a, side, -axis, radius, segments / 2, color);
                arc(b, side, axis, radius, segments / 2, color);
            }
        }

        void AABB(Vec low, Vec high, Vec color)
        {
            Corners points;
            for (unsigned i = 0; i < 8; ++i)
                points[i] = {i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
            edges(points, color);
        }

        void OBB(const Matrix& transform, Vec halfExtents, Vec color)
        {
            Corners points;
            for (unsigned i = 0; i < 8; ++i)
            {
                const Vec sign(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
                points[i] = Vec(transform * glm::vec4(sign * halfExtents, 1));
            }
            edges(points, color);
        }

        void Bounds(const Matrix& model, const Math::BoundingBox& box, Vec color)
        {
            Matrix transform = model;
            transform[3] = model * glm::vec4(box.center, 1);
            OBB(transform, box.extents, color);
        }

        // Transform the three local great circles, including any non-uniform scale or shear.
        void Bounds(const Matrix& model, const Math::BoundingSphere& sphere, Vec color)
        {
            if (!(sphere.radius > 0))
                return;
            const Vec center(model * glm::vec4(sphere.center, 1));
            for (int i = 0; i < 3; ++i)
                arc(center, Vec(model[i]), Vec(model[(i + 1) % 3]), sphere.radius, segments, color);
        }

        void Cube(Vec center, float side, Vec color)
        {
            if (side > 0)
                AABB(center - Vec(side * .5f), center + Vec(side * .5f), color);
        }

        void Axes(const Matrix& transform, float length = 1)
        {
            const Vec origin(transform[3]);
            for (int i = 0; i < 3; ++i)
            {
                const Vec axis(transform[i]);
                if (glm::length(axis) > epsilon)
                    Arrow(origin, origin + glm::normalize(axis) * length,
                          i == 0   ? Color::Red
                          : i == 1 ? Color::Green
                                   : Color::Blue);
            }
        }

        void Grid(int cells, float spacing, Vec color = {.19f, .25f, .34f}, Vec center = Vec(0))
        {
            if (cells <= 0 || !(spacing > 0))
                return;
            const float half = cells * spacing * .5f;
            for (size_t i = 0; i <= size_t(cells); ++i)
            {
                const float p = i * spacing - half;
                Line(center + Vec(-half, 0, p), center + Vec(half, 0, p), color);
                Line(center + Vec(p, 0, -half), center + Vec(p, 0, half), color);
            }
        }

        // The default clip range is Vulkan [0,1]. For perspectiveNO pass -1 as nearClip.
        bool Frustum(const Matrix& viewProjection, Vec color = Color::Yellow, float nearClip = Math::Frustum::NearZO)
        {
            const auto points = Math::Frustum::WorldCorners(viewProjection, nearClip);
            if (!points)
                return false;

            edges(*points, color);
            return true;
        }

        // Transform normals with the inverse transpose and tangents with the linear part.
        void Basis(Vec position, Vec normal, Vec tangent, float length = .2f)
        {
            if (glm::length(normal) > epsilon)
                Line(position, position + glm::normalize(normal) * length, Color::Cyan);
            if (glm::length(tangent) > epsilon)
                Line(position, position + glm::normalize(tangent) * length, Color::Red);
        }

        void PointLight(Vec position, float radius, Vec color)
        {
            if (!(radius > 0))
                return;
            Sphere(position, radius * .55f, color);
            for (const auto& axis : {Vec(1, 0, 0), Vec(0, 1, 0), Vec(0, 0, 1)})
                Line(position - axis * radius, position + axis * radius, color);
        }

        void SpotLight(Vec position, Vec direction, float length, float halfAngle, Vec color)
        {
            if (!(length > 0 && halfAngle > 0 && halfAngle < glm::half_pi<float>()) ||
                glm::length(direction) < epsilon)
                return;
            const Vec axis = glm::normalize(direction);
            const Vec center = position + length * axis;
            const float radius = length * std::tan(halfAngle);
            const Vec u = perpendicular(axis);
            const Vec v = glm::cross(axis, u);
            Circle(center, axis, radius, color);
            for (Vec side : {u, -u, v, -v})
                Line(position, center + side * radius, color);
        }

        // One world position per joint. A negative parent marks a root.
        bool Skeleton(std::span<const Vec> joints, std::span<const int> parents, Vec color,
                      float jointRadius = .025f)
        {
            if (joints.size() != parents.size())
                return false;
            for (size_t i = 0; i < parents.size(); ++i)
                if (parents[i] >= 0 && (size_t(parents[i]) >= joints.size() || size_t(parents[i]) == i))
                    return false;
            for (size_t i = 0; i < joints.size(); ++i)
            {
                if (parents[i] >= 0)
                    Line(joints[parents[i]], joints[i], color);
                if (jointRadius > 0)
                {
                    // Three diamond outlines keep even large rigs inexpensive.
                    const Vec x(jointRadius, 0, 0), y(0, jointRadius, 0), z(0, 0, jointRadius);
                    for (const auto& axes : {std::pair{x, y}, std::pair{x, z}, std::pair{y, z}})
                        Rectangle(joints[i], (axes.first + axes.second) * .5f,
                                  (axes.first - axes.second) * .5f, color);
                }
            }
            return true;
        }

      private:
        static constexpr int segments = 40;
        static constexpr float epsilon = 1.e-6f;
        Depth depth{};
        std::vector<Vertex> tested, overlay;

        static Vec perpendicular(Vec n)
        {
            const Vec helper = std::abs(n.y) < .9f ? Vec(0, 1, 0) : Vec(1, 0, 0);
            return glm::normalize(glm::cross(n, helper));
        }

        void arc(Vec center, Vec x, Vec y, float radius, int steps, Vec color)
        {
            static const auto unitCircle = []
            {
                std::array<glm::vec2, segments + 1> points{};
                for (int i = 0; i < segments; ++i)
                {
                    const float angle = glm::two_pi<float>() * i / segments;
                    points[i] = {std::cos(angle), std::sin(angle)};
                }
                points[segments] = points[0];
                return points;
            }();
            Vec previous = center + radius * x;
            for (int i = 1; i <= steps; ++i)
            {
                const Vec next = center + radius * (x * unitCircle[i].x + y * unitCircle[i].y);
                Line(previous, next, color);
                previous = next;
            }
        }

        void edges(const Corners& points, Vec color)
        {
            for (unsigned i = 0; i < 8; ++i)
                for (unsigned bit : {1u, 2u, 4u})
                    if (!(i & bit))
                        Line(points[i], points[i | bit], color);
        }
    };
} // namespace Eugenix::Debug
