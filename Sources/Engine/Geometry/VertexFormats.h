#pragma once

#include "Primitives.h"
#include <initializer_list>

namespace Eugenix::Geometry
{
    enum class VertexFormat
    {
        Position,
        PositionNormal,
        Textured,
        TangentSpace
    };

    struct PositionNormalVertex
    {
        glm::vec3 position, normal;
    };

    struct VertexAttribute
    {
        uint32_t components;
        uint32_t offset;
    };

    // The callback consumes the vertex stream immediately. Indices are unchanged.
    template <class F> auto WithVertices(const MeshData& mesh, VertexFormat format, F consume)
    {
        using Layout = std::initializer_list<VertexAttribute>;
        if (format == VertexFormat::Position)
            return consume(mesh.Positions(), Layout{{3, 0}});

        if (format == VertexFormat::PositionNormal)
        {
            using PN = PositionNormalVertex;
            return consume(mesh.PositionNormals<PN>(),
                           Layout{{3, offsetof(PN, position)}, {3, offsetof(PN, normal)}});
        }

        if (format == VertexFormat::Textured)
        {
            struct PNUV
            {
                glm::vec3 position, normal;
                glm::vec2 uv;
            };
            std::vector<PNUV> vertices;
            vertices.reserve(mesh.vertices.size());
            for (const auto& v : mesh.vertices)
                vertices.push_back({v.position, v.normal, v.uv});

            return consume(
                vertices,
                Layout{{3, offsetof(PNUV, position)}, {3, offsetof(PNUV, normal)}, {2, offsetof(PNUV, uv)}});
        }

        // Shaders read tangent.xyz and the sign as separate attributes.
        return consume(mesh.vertices, Layout{{3, offsetof(Vertex, position)},
                                             {3, offsetof(Vertex, normal)},
                                             {2, offsetof(Vertex, uv)},
                                             {3, offsetof(Vertex, tangent)},
                                             {1, offsetof(Vertex, tangent) + offsetof(glm::vec4, w)}});
    }
} // namespace Eugenix::Geometry
