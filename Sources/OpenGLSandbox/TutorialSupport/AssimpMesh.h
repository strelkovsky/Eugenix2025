#pragma once

#include <cstddef>
#include <stdexcept>

#include <assimp/mesh.h>

#include "Geometry.h"

namespace Eugenix::Tutorial
{
    inline MeshData<Vertex> MakeMeshData(const aiMesh& mesh)
    {
        if (!mesh.HasPositions() || !mesh.HasNormals() || !mesh.HasTextureCoords(0))
        {
            throw std::runtime_error("Mesh requires positions, normals and UV channel 0");
        }
        if (!mesh.HasFaces())
        {
            throw std::runtime_error("Mesh has no faces");
        }

        MeshData<Vertex> data;
        data.vertices.reserve(mesh.mNumVertices);
        for (unsigned i = 0; i < mesh.mNumVertices; ++i)
        {
            const auto& position = mesh.mVertices[i];
            const auto& normal = mesh.mNormals[i];
            const auto& uv = mesh.mTextureCoords[0][i];
            data.vertices.push_back({
                { position.x, position.y, position.z },
                { normal.x, normal.y, normal.z },
                { uv.x, uv.y }
            });
        }

        data.indices.reserve(static_cast<std::size_t>(mesh.mNumFaces) * 3);
        for (unsigned i = 0; i < mesh.mNumFaces; ++i)
        {
            const aiFace& face = mesh.mFaces[i];
            if (face.mNumIndices != 3 || !face.mIndices)
            {
                throw std::runtime_error("Mesh requires indexed triangles");
            }
            for (unsigned corner = 0; corner < 3; ++corner)
            {
                const auto index = face.mIndices[corner];
                if (index >= mesh.mNumVertices)
                {
                    throw std::runtime_error("Face index exceeds vertex count");
                }
                data.indices.push_back(index);
            }
        }
        return data;
    }
}
