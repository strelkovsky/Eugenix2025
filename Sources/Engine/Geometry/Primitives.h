#pragma once
#include "TangentSpace.h"
#include "MeshBounds.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <cmath>
#include <cstdint>
#include <expected>
#include <cstddef>
#include <vector>

namespace Eugenix::Geometry
{
    struct Vertex
    {
        glm::vec3 position, normal;
        glm::vec2 uv;
        // Reconstruct the bitangent as tangent.w * cross(normal, tangent.xyz).
        glm::vec4 tangent;
    };

    struct MeshData
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        [[nodiscard]] std::optional<MeshBounds> Bounds() const
        {
            return ComputeBounds(vertices, &Vertex::position);
        }

        // Keep the compact GPU layouts of the samples that only need part of the vertex.
        template <class T> std::vector<T> PositionNormals() const
        {
            std::vector<T> result;
            result.reserve(vertices.size());
            for (const auto& v : vertices)
                result.push_back({v.position, v.normal});
            return result;
        }

        std::vector<glm::vec3> Positions() const
        {
            std::vector<glm::vec3> result;
            result.reserve(vertices.size());
            for (const auto& v : vertices)
                result.push_back(v.position);
            return result;
        }
    };

    using Result = std::expected<MeshData, const char*>;

    namespace Detail
    {
        inline bool positive(float value)
        {
            return std::isfinite(value) && value > 0;
        }

        // A cell has corners a,b on its first row and c,d on the next.
        inline void cell(MeshData& mesh, uint32_t a, uint32_t stride)
        {
            const uint32_t b = a + 1, c = a + stride, d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
        }

        // The two triangles use the same diagonal as the indexed tutorial meshes.
        inline void face(MeshData& mesh, glm::vec3 center, glm::vec3 u, glm::vec3 v, glm::vec3 normal)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            const auto t = CalculateTangentBasis(normal, u, v);
            mesh.vertices.push_back({center - u - v, normal, {0, 0}, t});
            mesh.vertices.push_back({center + u - v, normal, {1, 0}, t});
            mesh.vertices.push_back({center + u + v, normal, {1, 1}, t});
            mesh.vertices.push_back({center - u + v, normal, {0, 1}, t});
            mesh.indices.insert(mesh.indices.end(),
                                {first, first + 1, first + 2, first, first + 2, first + 3});
        }

        // Revolve the profile from north to south. A capsule inserts a vertical strip
        // between the two equators. Each pole uses one UV midpoint per sector.
        inline Result roundMesh(uint32_t segments, uint32_t rings, float radius, float cylinder)
        {
            if (segments < 3 || rings < 2 || !positive(radius) || !std::isfinite(cylinder) || cylinder < 0)
                return std::unexpected("Invalid radius, cylinder length or sphere subdivision");
            const uint64_t rows = uint64_t(rings) - 1 + (cylinder > 0);
            if (rows * segments > UINT32_MAX / 6)
                return std::unexpected("Too many triangle indices");
            const double arc = glm::pi<double>() * radius;
            const double length = arc + cylinder;
            const float half = cylinder * .5f;
            if (!std::isfinite(radius + half))
                return std::unexpected("Capsule extent is not representable");

            MeshData mesh;
            mesh.vertices.reserve(2 * segments + rows * (segments + 1));
            mesh.indices.reserve(6 * segments * rows);
            const uint32_t stride = segments + 1;
            // Compute each longitude once. Poles use the midpoint of each UV sector.
            std::vector<glm::vec2> meridians;
            meridians.reserve(stride);
            for (uint32_t j = 0; j < segments; ++j)
            {
                const double phi = glm::two_pi<double>() * j / segments;
                meridians.emplace_back(float(std::cos(phi)), float(std::sin(phi)));
            }
            meridians.push_back(meridians.front());

            auto addRing = [&](uint32_t i, bool lower)
            {
                const bool pole = i == 0 || i == rings;
                const double angle = glm::pi<double>() * i / rings;
                const float radial = pole ? 0.f : float(std::sin(angle));
                const float ny = 2 * i == rings ? 0.f : float(std::cos(angle));
                const float v = float((arc * i / rings + (lower ? cylinder : 0)) / length);
                for (uint32_t j = 0; j < (pole ? segments : stride); ++j)
                {
                    const float u = (float(j) + (pole ? .5f : 0.f)) / segments;
                    const glm::vec2 dir =
                        pole ? glm::normalize(meridians[j] + meridians[j + 1]) : meridians[j];
                    const float x = dir.x, z = dir.y;
                    const glm::vec3 normal(radial * x, ny, radial * z);
                    const glm::vec3 center(0, lower ? -half : half, 0);
                    mesh.vertices.push_back({center + normal * radius, normal, {u, v}, {-z, 0, x, 1}});
                }
            };
            for (uint32_t i = 0; i <= rings; ++i)
            {
                addRing(i, 2 * i > rings);
                if (cylinder > 0 && 2 * i == rings)
                    addRing(i, true);
            }

            const uint32_t first = segments;
            const uint32_t last = first + (uint32_t(rows) - 1) * stride;
            const uint32_t south = last + stride;
            for (uint32_t j = 0; j < segments; ++j)
                mesh.indices.insert(mesh.indices.end(), {j, first + j + 1, first + j});
            for (uint32_t row = first; row < last; row += stride)
                for (uint32_t j = 0; j < segments; ++j)
                    cell(mesh, row + j, stride);
            for (uint32_t j = 0; j < segments; ++j)
                mesh.indices.insert(mesh.indices.end(), {last + j, last + j + 1, south + j});
            return mesh;
        }
    } // namespace Detail

    // Centered in XZ, normal +Y, increasing V points toward -Z.
    [[nodiscard]] inline Result CreatePlane(float width = 1, float depth = 1, uint32_t columns = 1,
                                            uint32_t rows = 1)
    {
        if (!Detail::positive(width) || !Detail::positive(depth) || !columns || !rows)
            return std::unexpected("Invalid plane dimensions or subdivision");
        if (uint64_t(columns) * rows > UINT32_MAX / 6)
            return std::unexpected("Too many plane indices");
        MeshData mesh;
        mesh.vertices.reserve(size_t(columns + 1) * (rows + 1));
        mesh.indices.reserve(size_t(columns) * rows * 6);
        for (uint32_t y = 0; y <= rows; ++y)
            for (uint32_t x = 0; x <= columns; ++x)
            {
                const float u = float(x) / columns, v = float(y) / rows;
                mesh.vertices.push_back(
                    {{(u - .5f) * width, 0, (.5f - v) * depth}, {0, 1, 0}, {u, v}, {1, 0, 0, 1}});
                if (y && x)
                    Detail::cell(mesh, (y - 1) * (columns + 1) + x - 1, columns + 1);
            }
        return mesh;
    }

    // Centered in XY. Unlike sprites, texture V increases toward +Y.
    [[nodiscard]] inline Result CreateQuad(float width = 1, float height = 1)
    {
        if (!Detail::positive(width) || !Detail::positive(height))
            return std::unexpected("Invalid quad dimensions");
        MeshData mesh;
        Detail::face(mesh, glm::vec3(0), {width * .5f, 0, 0}, {0, height * .5f, 0}, {0, 0, 1});
        return mesh;
    }

    [[nodiscard]] inline Result CreateBox(float width = 1, float height = 1, float depth = 1)
    {
        if (!Detail::positive(width) || !Detail::positive(height) || !Detail::positive(depth))
            return std::unexpected("Invalid box dimensions");
        MeshData mesh;
        mesh.vertices.reserve(24);
        mesh.indices.reserve(36);
        const glm::vec3 half = glm::vec3(width, height, depth) * .5f;
        const glm::mat3 axes(1);
        for (int i = 0; i < 3; ++i)
            for (float sign : {1.f, -1.f})
            {
                const auto n = axes[i] * sign;
                const auto u = axes[(i + 1) % 3];
                Detail::face(mesh, n * half, u * half, glm::cross(n, u) * half, n);
            }
        return mesh;
    }

    [[nodiscard]] inline Result CreateSphere(uint32_t segments = 32, uint32_t rings = 16, float radius = 1)
    {
        return Detail::roundMesh(segments, rings, radius, 0);
    }

    // Height is measured between the hemisphere centers. Total height is cylinderHeight+2*radius.
    [[nodiscard]] inline Result CreateCapsule(uint32_t segments = 32, uint32_t hemisphereRings = 8,
                                              float radius = 1, float cylinderHeight = 1)
    {
        if (hemisphereRings > UINT32_MAX / 2)
            return std::unexpected("Too many capsule rings");
        return Detail::roundMesh(segments, 2 * hemisphereRings, radius, cylinderHeight);
    }

    // XY sprite, +Z front, UV (0,0) at top left as in the original sprite generator.
    [[nodiscard]] inline Result CreateSprite(glm::vec2 low = {-.5f, -.5f}, glm::vec2 high = {.5f, .5f})
    {
        const auto size = high - low;
        if (!Detail::positive(size.x) || !Detail::positive(size.y))
            return std::unexpected("Invalid sprite rectangle");
        MeshData mesh;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x)
                mesh.vertices.push_back({{x ? high.x : low.x, y ? high.y : low.y, 0},
                                         {0, 0, 1},
                                         {float(x), float(1 - y)},
                                         {1, 0, 0, -1}});
        Detail::cell(mesh, 0, 2);
        return mesh;
    }

    [[nodiscard]] inline Result CreatePyramid(float side = 2, float height = 2.4f)
    {
        if (!Detail::positive(side) || !Detail::positive(height))
            return std::unexpected("Invalid pyramid dimensions");
        const float h = side * .5f;
        const glm::vec3 base[] = {{-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h}};
        const glm::vec3 top(0, height - h, 0);
        MeshData mesh;
        mesh.vertices.reserve(16);
        mesh.indices.reserve(18);
        for (int i = 0; i < 4; ++i)
        {
            const auto a = base[i], b = base[(i + 1) % 4];
            const auto normal = glm::normalize(glm::cross(top - a, b - a));
            const auto tangent = CalculateTangentBasis(normal, b - a, top - a);
            const auto first = uint32_t(mesh.vertices.size());
            mesh.vertices.push_back({a, normal, {0, 0}, tangent});
            mesh.vertices.push_back({top, normal, {.5f, 1}, tangent});
            mesh.vertices.push_back({b, normal, {1, 0}, tangent});
            mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
        }
        Detail::face(mesh, {0, -h, 0}, {h, 0, 0}, {0, 0, h}, {0, -1, 0});
        return mesh;
    }
} // namespace Eugenix::Geometry
