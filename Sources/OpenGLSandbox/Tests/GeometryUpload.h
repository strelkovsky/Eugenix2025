#pragma once

#include "Engine/Geometry/VertexFormats.h"
#include "Core/Data.h"
#include "Render/OpenGL/VertexArray.h"

namespace Eugenix::Tutorial
{
    [[nodiscard]] inline bool UploadGeometry(const Geometry::MeshData& mesh, Geometry::VertexFormat format,
                                             Render::OpenGL::VertexArray& array,
                                             Render::OpenGL::Buffer& vertices,
                                             Render::OpenGL::Buffer& indices, uint32_t& indexCount)
    {
        if (mesh.vertices.empty() || mesh.indices.empty())
            return false;

        indices.Create();
        indices.Storage(Core::MakeData(mesh.indices));
        indexCount = static_cast<uint32_t>(mesh.indices.size());

        array.Create();
        array.AttachIndices(indices);
        Geometry::WithVertices(mesh, format, [&](const auto& data, auto layout)
        {
            vertices.Create();
            vertices.Storage(Core::MakeData(data));
            array.AttachVertices(0, vertices, sizeof(data.front()));
            uint32_t location = 0;
            for (const auto& attribute : layout)
                array.Attribute({location++, static_cast<int32_t>(attribute.components),
                                 Render::DataType::Float, false, attribute.offset});
        });
        return true;
    }

    [[nodiscard]] inline bool UploadGeometry(const Geometry::Result& mesh, Geometry::VertexFormat format,
                                             Render::OpenGL::VertexArray& array,
                                             Render::OpenGL::Buffer& vertices,
                                             Render::OpenGL::Buffer& indices, uint32_t& indexCount)
    {
        return mesh && UploadGeometry(*mesh, format, array, vertices, indices, indexCount);
    }
} // namespace Eugenix::Tutorial
