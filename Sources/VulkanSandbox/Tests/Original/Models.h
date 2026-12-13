#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Geometry.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    inline Result<Geometry> assimpGeometry(const aiMesh& source)
    {
        if (!source.HasPositions() || !source.HasFaces())
            return fail(ErrorKind::Asset, "Missing mesh data");
        Geometry data;
        data.vertices.reserve(source.mNumVertices);
        for (unsigned i = 0; i < source.mNumVertices; ++i)
        {
            const auto& p = source.mVertices[i];
            const auto uv = source.HasTextureCoords(0) ? source.mTextureCoords[0][i] : aiVector3D{};
            data.vertices.push_back({{p.x, p.y, p.z}, {uv.x, uv.y}});
        }
        for (unsigned i = 0; i < source.mNumFaces; ++i)
        {
            const auto& face = source.mFaces[i];
            if (face.mNumIndices != 3)
                return fail(ErrorKind::Asset, "Expected triangle faces");
            data.indices.insert(data.indices.end(), face.mIndices, face.mIndices + 3);
        }
        return data;
    }

    inline constexpr unsigned objFlags =
        aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_JoinIdenticalVertices;

    inline Result<std::vector<Geometry>> loadShapes(const fs::path& path, unsigned expected)
    {
        Assimp::Importer importer;
        const auto* source = importer.ReadFile(path.string(), objFlags);
        if (!source || source->mNumMeshes != expected)
            return fail(ErrorKind::Asset,
                        "Cannot load shapes from " + path.string() + ": " + importer.GetErrorString());
        std::vector<Geometry> shapes(expected);
        for (unsigned i = 0; i < expected; ++i)
            EX_ASSIGN(shapes[i], assimpGeometry(*source->mMeshes[i]));
        return shapes;
    }
} // namespace Eugenix::Vulkan::Tutorial::Original
