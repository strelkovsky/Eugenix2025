#pragma once

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <glm/glm.hpp>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace Eugenix::Assets
{
    inline constexpr unsigned ObjFlags = aiProcess_Triangulate | aiProcess_FlipUVs |
                                         aiProcess_JoinIdenticalVertices;
    inline constexpr unsigned StaticGltfFlags = aiProcess_Triangulate | aiProcess_FlipUVs |
                                                aiProcess_GenSmoothNormals | aiProcess_PreTransformVertices;

    inline bool ValidTriangles(const aiMesh& mesh)
    {
        if (!mesh.HasPositions() || !mesh.HasFaces())
            return false;
        for (unsigned i = 0; i < mesh.mNumFaces; ++i)
        {
            const auto& face = mesh.mFaces[i];
            if (face.mNumIndices != 3 || !face.mIndices)
                return false;
            for (unsigned j = 0; j < 3; ++j)
                if (face.mIndices[j] >= mesh.mNumVertices)
                    return false;
        }
        return true;
    }

    // The scene belongs to the caller's importer until the next import or destruction.
    [[nodiscard]] inline std::expected<const aiScene*, std::string>
    ReadScene(Assimp::Importer& importer, const std::filesystem::path& path, unsigned flags)
    {
        const auto name = path.string();
        const auto* scene = importer.ReadFile(name, flags);
        if (!scene)
            return std::unexpected(name + ": " + importer.GetErrorString());
        if ((scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode || !scene->HasMeshes())
            return std::unexpected("Incomplete scene in " + name);

        for (unsigned i = 0; i < scene->mNumMeshes; ++i)
        {
            const auto* mesh = scene->mMeshes[i];
            if (!mesh || !ValidTriangles(*mesh))
                return std::unexpected("Invalid triangle mesh " + std::to_string(i) + " in " + name);
            if (!scene->mMaterials || mesh->mMaterialIndex >= scene->mNumMaterials ||
                !scene->mMaterials[mesh->mMaterialIndex])
                return std::unexpected("Invalid material in " + name);
        }
        return scene;
    }

    inline glm::mat4 ToMatrix(const aiMatrix4x4& m)
    {
        glm::mat4 result;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                result[j][i] = m[i][j];
        return result;
    }

    struct MeshVertex
    {
        glm::vec3 position, normal;
        glm::vec2 uv;
    };

    inline MeshVertex ReadVertex(const aiMesh& mesh, unsigned index)
    {
        const auto& p = mesh.mVertices[index];
        const auto n = mesh.HasNormals() ? mesh.mNormals[index] : aiVector3D{};
        const auto uv = mesh.HasTextureCoords(0) ? mesh.mTextureCoords[0][index] : aiVector3D{};
        return {{p.x, p.y, p.z}, {n.x, n.y, n.z}, {uv.x, uv.y}};
    }

    // Keep indices local to this mesh. Multi-mesh draws supply a separate base vertex.
    template <class Vertex, class Convert>
    void AppendMesh(const aiMesh& mesh, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices,
                    Convert convert)
    {
        vertices.reserve(vertices.size() + mesh.mNumVertices);
        for (unsigned i = 0; i < mesh.mNumVertices; ++i)
            vertices.push_back(convert(ReadVertex(mesh, i)));

        indices.reserve(indices.size() + std::size_t(mesh.mNumFaces) * 3);
        for (unsigned i = 0; i < mesh.mNumFaces; ++i)
        {
            const auto* triangle = mesh.mFaces[i].mIndices;
            indices.insert(indices.end(), triangle, triangle + 3);
        }
    }
} // namespace Eugenix::Assets
