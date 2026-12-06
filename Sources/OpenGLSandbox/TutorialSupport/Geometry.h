#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <glm/glm.hpp>

namespace Eugenix::Tutorial
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 uv;
    };

    struct TangentVertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 uv;
        glm::vec3 tangent;
        float handedness;
    };

    template <typename VertexType>
    struct MeshData
    {
        std::vector<VertexType> vertices;
        std::vector<uint32_t> indices;
    };

    inline MeshData<Vertex> MakeCube()
    {
        const std::array<glm::vec3, 6> normals =
        {{
            { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 },
            { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
        }};
        const std::array<glm::vec3, 6> tangents =
        {{
            { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
            { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }
        }};
        const std::array<glm::vec2, 4> uvs = {{{ 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }}};
        MeshData<Vertex> mesh;
        mesh.vertices.reserve(24);
        mesh.indices.reserve(36);
        for (size_t face = 0; face < normals.size(); ++face)
        {
            const auto n = normals[face];
            const auto u = tangents[face];
            const auto v = glm::cross(n, u);
            const std::array<glm::vec3, 4> corners = { n - u - v, n + u - v, n + u + v, n - u + v };
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (size_t i = 0; i < corners.size(); ++i)
            {
                mesh.vertices.push_back({ corners[i], n, uvs[i] });
            }
            mesh.indices.insert(mesh.indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 });
        }
        return mesh;
    }

    inline MeshData<TangentVertex> MakeTangentPlane()
    {
        const std::array<glm::vec3, 4> positions = {{
            { -2, -2, 0 }, { 2, -2, 0 }, { 2, 2, 0 }, { -2, 2, 0 }
        }};
        const std::array<glm::vec2, 4> uvs = {{
            { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }
        }};

        // Both triangles have the same UV gradients, so all four corners share a tangent basis.
        const auto edge1 = positions[1] - positions[0];
        const auto edge2 = positions[2] - positions[0];
        const auto duv1 = uvs[1] - uvs[0];
        const auto duv2 = uvs[2] - uvs[0];
        const float inverseDeterminant = 1.0f / (duv1.x * duv2.y - duv1.y * duv2.x);
        const auto tangent = glm::normalize((edge1 * duv2.y - edge2 * duv1.y) * inverseDeterminant);
        const auto bitangent = (edge2 * duv1.x - edge1 * duv2.x) * inverseDeterminant;
        const glm::vec3 normal(0, 0, 1);
        const float handedness = glm::dot(glm::cross(normal, tangent), bitangent) < 0.0f ? -1.0f : 1.0f;

        MeshData<TangentVertex> mesh;
        mesh.vertices.reserve(positions.size());
        for (size_t i = 0; i < positions.size(); ++i)
        {
            mesh.vertices.push_back({ positions[i], normal, uvs[i], tangent, handedness });
        }
        mesh.indices = { 0, 1, 2, 0, 2, 3 };
        return mesh;
    }

    inline MeshData<Vertex> MakeSphere(uint32_t rings, uint32_t segments, float radius = 1.0f)
    {
        if (rings < 2 || segments < 3 || rings > 4096 || segments > 4096 || !std::isfinite(radius) || radius <= 0.0f)
        {
            throw std::invalid_argument("Invalid sphere tessellation");
        }

        constexpr float pi = 3.14159265359f;
        MeshData<Vertex> mesh;
        mesh.vertices.reserve(static_cast<size_t>(rings + 1) * (segments + 1));
        mesh.indices.reserve(static_cast<size_t>(rings) * segments * 6);
        for (uint32_t y = 0; y <= rings; ++y)
        {
            for (uint32_t x = 0; x <= segments; ++x)
            {
                const float theta = pi * float(y) / float(rings);
                const float phi = 2.0f * pi * float(x) / float(segments);
                const glm::vec3 normal(
                    std::sin(theta) * std::cos(phi), std::cos(theta),
                    std::sin(theta) * std::sin(phi)
                );
                mesh.vertices.push_back({ normal * radius, normal, { float(x) / float(segments), float(y) / float(rings) } });
            }
        }
        for (uint32_t y = 0; y < rings; ++y)
        {
            for (uint32_t x = 0; x < segments; ++x)
            {
                const uint32_t a = y * (segments + 1) + x;
                const uint32_t b = a + segments + 1;
                mesh.indices.insert(mesh.indices.end(), { a, a + 1, b, a + 1, b + 1, b });
            }
        }
        return mesh;
    }
}
