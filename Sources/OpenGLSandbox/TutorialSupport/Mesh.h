#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>

#include "Geometry.h"
#include "Core/Data.h"
#include "Render/Attribute.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/VertexArray.h"

namespace Eugenix::Tutorial
{
    // Explicit lifetime: Destroy must run while the OpenGL context is alive.
    class Mesh final
    {
    public:
        Mesh() = default;
        Mesh(const Mesh&) = delete;
        Mesh& operator=(const Mesh&) = delete;

        template <typename VertexType>
        void Create(const MeshData<VertexType>& data, std::span<const Render::Attribute> attributes)
        {
            if (_vertices.NativeHandle() || _indices.NativeHandle() || _array.NativeHandle())
            {
                throw std::logic_error("Mesh has already been created");
            }
            if (data.vertices.empty() || data.indices.empty() || data.indices.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max()))
            {
                throw std::invalid_argument("Mesh requires vertices and a valid index count");
            }
            if (std::any_of(data.indices.begin(), data.indices.end(),
                [&](uint32_t index) { return index >= data.vertices.size(); }))
            {
                throw std::invalid_argument("Mesh index exceeds vertex count");
            }
            for (const auto& attribute : attributes)
            {
                if (attribute.binding != 0)
                {
                    throw std::invalid_argument("Mesh supports one vertex buffer binding");
                }
            }
            try
            {
                _vertices.Create();
                _vertices.Storage(Core::MakeData(data.vertices));
                _indices.Create();
                _indices.Storage(Core::MakeData(data.indices));
                _array.Create();
                _array.AttachVertices(0, _vertices, sizeof(VertexType));
                _array.AttachIndices(_indices);
                for (const auto& attribute : attributes)
                {
                    _array.Attribute(attribute);
                }
                _indexCount = static_cast<uint32_t>(data.indices.size());
            }
            catch (...)
            {
                Destroy();
                throw;
            }
        }

        void Bind() { _array.Bind(); }

        // The caller can bind once and draw multiple objects or passes.
        void DrawBound() const
        {
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles, _indexCount, Render::DataType::UInt
            );
        }

        void Destroy()
        {
            _array.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _indexCount = 0;
        }

    private:
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _array;
        uint32_t _indexCount{};
    };

    inline constexpr std::array<Render::Attribute, 3> PositionNormalUV =
    {{
        { 0, 3, Render::DataType::Float, false, offsetof(Vertex, position) },
        { 1, 3, Render::DataType::Float, false, offsetof(Vertex, normal) },
        { 2, 2, Render::DataType::Float, false, offsetof(Vertex, uv) }
    }};

    inline constexpr std::array<Render::Attribute, 5> PositionNormalUVTangent =
    {{
        { 0, 3, Render::DataType::Float, false, offsetof(TangentVertex, position) },
        { 1, 3, Render::DataType::Float, false, offsetof(TangentVertex, normal) },
        { 2, 2, Render::DataType::Float, false, offsetof(TangentVertex, uv) },
        { 3, 3, Render::DataType::Float, false, offsetof(TangentVertex, tangent) },
        { 4, 1, Render::DataType::Float, false, offsetof(TangentVertex, handedness) }
    }};
}
