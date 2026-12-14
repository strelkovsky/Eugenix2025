#pragma once

#include "MaterialMap.h"
#include "Engine/Assets/Assimp.h"
#include "Engine/Geometry/Primitives.h"

namespace Eugenix::Sandbox::Pbr
{
    enum class Asset
    {
        DamagedHelmet,
        ClearcoatWicker
    };

    struct Factors
    {
        glm::vec4 baseColor{1.0f};
        float metallic{1.0f};
        float roughness{1.0f};
        float clearcoat{};
        float coatRoughness{};
    };

    struct Model
    {
        Geometry::MeshData mesh;
        Factors factors;
        MaterialMap baseColor, metallicRoughness, normal, occlusion, emissive, clearcoatNormal;
    };

    // The two lessons use single-mesh glTF files with external textures.
    [[nodiscard]] inline std::expected<Model, std::string>
    Import(const std::filesystem::path& path, Asset asset)
    {
        Assimp::Importer importer;
        auto scene = Assets::ReadScene(importer, path, Assets::StaticGltfFlags);
        if (!scene)
            return std::unexpected(scene.error());
        const auto& source = **scene;
        if (source.mNumMeshes != 1)
            return std::unexpected("Expected one mesh in " + path.string());
        const auto& mesh = *source.mMeshes[0];
        if (!mesh.HasNormals() || !mesh.HasTextureCoords(0))
            return std::unexpected("Missing normals or UVs in " + path.string());

        Model model;
        const auto& material = *source.mMaterials[mesh.mMaterialIndex];
        auto& factors = model.factors;
        aiColor4D color(1, 1, 1, 1);
        material.Get(AI_MATKEY_BASE_COLOR, color);
        factors.baseColor = {color.r, color.g, color.b, color.a};
        material.Get(AI_MATKEY_METALLIC_FACTOR, factors.metallic);
        material.Get(AI_MATKEY_ROUGHNESS_FACTOR, factors.roughness);

        const auto map = [&](MaterialMap& destination, aiTextureType type, unsigned index)
        {
            aiString file;
            if (material.GetTexture(type, index, &file) != AI_SUCCESS || !file.length || file.C_Str()[0] == '*')
                return false;
            destination.path = path.parent_path() / file.C_Str();
            destination.srgb = type == aiTextureType_BASE_COLOR || type == aiTextureType_EMISSIVE;
            return true;
        };

        if (!map(model.baseColor, AI_MATKEY_BASE_COLOR_TEXTURE) ||
            !map(model.metallicRoughness, AI_MATKEY_METALLIC_TEXTURE) ||
            !map(model.normal, aiTextureType_NORMALS, 0))
            return std::unexpected("Missing external PBR maps in " + path.string());

        if (asset == Asset::ClearcoatWicker)
        {
            if (material.Get(AI_MATKEY_CLEARCOAT_FACTOR, factors.clearcoat) != AI_SUCCESS ||
                material.Get(AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR, factors.coatRoughness) != AI_SUCCESS ||
                !map(model.clearcoatNormal, AI_MATKEY_CLEARCOAT_NORMAL_TEXTURE))
                return std::unexpected("Missing clearcoat factors or normal map in " + path.string());
        }
        else if (!map(model.occlusion, aiTextureType_LIGHTMAP, 0) ||
                 !map(model.emissive, aiTextureType_EMISSIVE, 0))
            return std::unexpected("Missing occlusion or emissive map in " + path.string());

        Assets::AppendMesh(mesh, model.mesh.vertices, model.mesh.indices, [](const Assets::MeshVertex& v)
        {
            return Geometry::Vertex{v.position, v.normal, v.uv, glm::vec4(0.0f)};
        });
        return model;
    }

    [[nodiscard]] inline std::expected<Model, std::string> Load(Asset asset)
    {
        namespace fs = std::filesystem;
        const fs::path file = asset == Asset::DamagedHelmet
            ? "Tutorial64/DamagedHelmet/DamagedHelmet.gltf"
            : "Tutorial65/ClearcoatWicker/ClearcoatWicker.gltf";

        std::error_code ec;
        auto directory = fs::current_path(ec);
        if (ec)
            return std::unexpected("Cannot determine working directory");
        for (;;)
        {
            const auto path = directory / "Sources/OpenGLSandbox/Assets" / file;
            if (fs::is_regular_file(path, ec))
                return Import(path, asset);
            if (directory == directory.root_path())
                return std::unexpected("Cannot find " + file.string() + " in the project tree");
            directory = directory.parent_path();
        }
    }
} // namespace Eugenix::Sandbox::Pbr
