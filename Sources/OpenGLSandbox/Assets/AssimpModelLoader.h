#pragma once

#include "Engine/Assets/Assimp.h"
#include "Engine/Core/Log.h"

namespace Eugenix::Assets
{
    class AssimpModelLoader final
    {
    public:
        const aiScene* Load(const std::filesystem::path& path)
        {
            auto scene = ReadScene(_importer, path, ObjFlags | aiProcess_GenSmoothNormals);
            if (!scene)
            {
                LogError("{}", scene.error());
                return nullptr;
            }
            return *scene;
        }

    private:
        Assimp::Importer _importer;
    };
} // namespace Eugenix::Assets
