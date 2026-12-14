#pragma once

#include "App/SandboxApp.h"
#include "Assets/AssimpModelLoader.h"
#include "Render/Vertex.h"
#include "TextureUpload.h"

#include <map>

namespace Eugenix
{
    class AssimpLoaderApp final : public SandboxApp
    {
        struct Mesh
        {
            std::vector<Render::Vertex::PosNormalUV> vertices;
            std::vector<uint32_t> indices;
            unsigned materialIndex{};
        };

        struct Material
        {
            std::vector<Render::OpenGL::Texture2D*> diffuse, normal, specular;
        };

    protected:
        bool onInit() override
        {
            const std::filesystem::path path = "Models/nanosuit/nanosuit.obj";
            Assets::AssimpModelLoader loader;
            const auto* scene = loader.Load(path);
            if (!scene)
                return false;

            _materials.resize(scene->mNumMaterials);
            LogInfo("Materials count: {}", scene->mNumMaterials);
            for (unsigned i = 0; i < scene->mNumMaterials; ++i)
            {
                const auto& source = *scene->mMaterials[i];
                auto& material = _materials[i];
                LogInfo("Material {} - {}", i, source.GetName().C_Str());
                const auto directory = path.parent_path();
                const auto normals = source.GetTextureCount(aiTextureType_NORMALS)
                    ? aiTextureType_NORMALS : aiTextureType_HEIGHT;
                if (!loadMaps(source, directory, aiTextureType_DIFFUSE, material.diffuse) ||
                    !loadMaps(source, directory, normals, material.normal) ||
                    !loadMaps(source, directory, aiTextureType_SPECULAR, material.specular))
                    return false;
            }
            return processNode(*scene->mRootNode, *scene);
        }

        void onCleanup() override
        {
            _meshes.clear();
            _materials.clear();
            for (auto& [key, texture] : _textures)
                texture.Destroy();
            _textures.clear();
        }

    private:
        bool processNode(const aiNode& node, const aiScene& scene)
        {
            for (unsigned i = 0; i < node.mNumMeshes; ++i)
            {
                if (node.mMeshes[i] >= scene.mNumMeshes)
                    return false;
                const auto& source = *scene.mMeshes[node.mMeshes[i]];
                auto& mesh = _meshes.emplace_back();
                mesh.materialIndex = source.mMaterialIndex;
                LogInfo("Mesh {} uses material {}", source.mName.C_Str(), mesh.materialIndex);
                Assets::AppendMesh(source, mesh.vertices, mesh.indices, [](const Assets::MeshVertex& v)
                {
                    return Render::Vertex::PosNormalUV{v.position, v.normal, v.uv};
                });
            }

            for (unsigned i = 0; i < node.mNumChildren; ++i)
                if (!processNode(*node.mChildren[i], scene))
                    return false;
            return true;
        }

        bool loadMaps(const aiMaterial& material, const std::filesystem::path& directory, aiTextureType type,
                      std::vector<Render::OpenGL::Texture2D*>& maps)
        {
            for (unsigned i = 0; i < material.GetTextureCount(type); ++i)
            {
                aiString name;
                if (material.GetTexture(type, i, &name) != AI_SUCCESS)
                    return false;

                const Sandbox::MaterialMap map{directory / name.C_Str(), type == aiTextureType_DIFFUSE};
                auto [it, inserted] = _textures.try_emplace(std::make_pair(map.path, map.srgb));
                if (inserted && !Tutorial::LoadMaterialMap(it->second, map))
                    return false;
                maps.push_back(&it->second);
            }
            return true;
        }

        std::vector<Mesh> _meshes;
        std::vector<Material> _materials;
        std::map<std::pair<std::filesystem::path, bool>, Render::OpenGL::Texture2D> _textures;
    };
} // namespace Eugenix
