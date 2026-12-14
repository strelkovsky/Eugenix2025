#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Geometry.h"
#include "Engine/Assets/Assimp.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    inline Geometry assimpGeometry(const aiMesh& source)
    {
        Geometry data;
        Assets::AppendMesh(source, data.vertices, data.indices, [](const Assets::MeshVertex& v)
        {
            return Vertex{v.position, v.uv};
        });
        return data;
    }

    inline Result<std::vector<Geometry>> loadShapes(const fs::path& path, unsigned expected)
    {
        Assimp::Importer importer;
        auto scene = Assets::ReadScene(importer, path, Assets::ObjFlags);
        if (!scene)
            return fail(ErrorKind::Asset, scene.error());
        const auto& source = **scene;
        if (source.mNumMeshes != expected)
            return fail(ErrorKind::Asset, "Unexpected mesh count in " + path.string());

        std::vector<Geometry> shapes;
        shapes.reserve(expected);
        for (unsigned i = 0; i < expected; ++i)
            shapes.push_back(assimpGeometry(*source.mMeshes[i]));
        return shapes;
    }
} // namespace Eugenix::Vulkan::Tutorial::Original
