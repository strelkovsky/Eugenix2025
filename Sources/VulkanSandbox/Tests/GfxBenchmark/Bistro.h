#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Engine/Assets/Assimp.h"
#include "Engine/Geometry/MeshBounds.h"
#include <cstdlib>
#include <execution>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    inline fs::path directory()
    {
        char* value{};
        size_t length{};
        if (_dupenv_s(&value, &length, "EUGENIX_BISTRO") == 0 && value)
        {
            fs::path overridePath(value);
            std::free(value);
            if (!overridePath.empty())
                return overridePath;
        }

        const auto assets = fs::path(SANDBOX_ASSETS).lexically_normal();
        const auto local = assets / "Niagara/Bistro";
        std::error_code ec;
        if (fs::is_regular_file(local / "bistro.gltf", ec))
            return local;
        return (assets / "../../../Repo/Bin/x64/Niagara/Bistro").lexically_normal();
    }

    struct Material
    {
        Texture *albedo{}, *normal{}, *properties{}, *emission{};
        bool foliage{}, glass{};
    };

    struct Part
    {
        uint32_t material, first, count;
        int base;
        Math::BoundingBox bounds;
    };

    struct Model
    {
        std::vector<Assets::MeshVertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<Part> parts;
        std::vector<Material> materials;
    };

    struct Map
    {
        fs::path path;
        bool srgb;
        Texture** destination;
    };

    inline Result<> read(const fs::path& directory, Model& model, std::vector<Map>& maps)
    {
        Assimp::Importer importer;
        auto imported = Assets::ReadScene(importer, directory / "bistro.gltf", Assets::StaticGltfFlags);
        if (!imported)
            return fail(ErrorKind::Asset, imported.error() + ". Set EUGENIX_BISTRO to the Bistro directory.");
        const auto& scene = **imported;
        model.materials.resize(scene.mNumMaterials);
        std::vector<bool> used(scene.mNumMaterials);
        size_t vertexCount = 0, indexCount = 0;
        for (unsigned i = 0; i < scene.mNumMeshes; ++i)
        {
            const auto& mesh = *scene.mMeshes[i];
            vertexCount += mesh.mNumVertices;
            indexCount += 3ull * mesh.mNumFaces;
            used[mesh.mMaterialIndex] = true;
        }

        model.vertices.reserve(vertexCount);
        model.indices.reserve(indexCount);
        for (unsigned i = 0; i < scene.mNumMeshes; ++i)
        {
            const auto& mesh = *scene.mMeshes[i];
            const auto base = int(model.vertices.size());
            const auto first = uint32_t(model.indices.size());
            Assets::AppendMesh(mesh, model.vertices, model.indices, [](auto v) { return v; });
            const auto bounds = Geometry::ComputeBounds(std::span(model.vertices).subspan(base),
                                                        &Assets::MeshVertex::position);
            if (!bounds)
                return fail(ErrorKind::Asset, "Invalid Bistro mesh bounds");
            model.parts.push_back({mesh.mMaterialIndex, first, mesh.mNumFaces * 3, base, bounds->box});
        }

        for (unsigned i = 0; i < scene.mNumMaterials; ++i)
        {
            if (!used[i])
                continue;
            const auto& source = *scene.mMaterials[i];
            auto& target = model.materials[i];
            const std::string name = source.GetName().C_Str();
            target.foliage = name.contains("DoubleSided");
            target.glass = name.contains("Glass");
            aiString base, normal, emission;
            if (source.GetTexture(aiTextureType_BASE_COLOR, 0, &base) != AI_SUCCESS ||
                source.GetTexture(aiTextureType_NORMALS, 0, &normal) != AI_SUCCESS)
                return fail(ErrorKind::Asset, "Missing Bistro material maps for " + name);

            const fs::path normalPath = directory / normal.C_Str();
            maps.push_back({directory / base.C_Str(), true, &target.albedo});
            maps.push_back({normalPath, false, &target.normal});
            // The original Bistro specular maps retain roughness and metalness in G/B.
            aiString packed;
            if (source.GetTexture(aiTextureType_SPECULAR, 0, &packed) == AI_SUCCESS)
                maps.push_back({directory / packed.C_Str(), false, &target.properties});
            if (source.GetTexture(aiTextureType_EMISSIVE, 0, &emission) == AI_SUCCESS)
                maps.push_back({directory / emission.C_Str(), true, &target.emission});
        }
        return {};
    }

    // Decode small batches on workers. Vulkan resource creation stays on the render thread.
    inline Result<> loadMaps(std::span<const Map> maps, auto upload)
    {
        constexpr size_t batch = 12;
        while (!maps.empty())
        {
            const auto current = maps.first(std::min(maps.size(), batch));
            std::array<Result<ImageData>, batch> images;
            std::transform(std::execution::par, current.begin(), current.end(), images.begin(),
                           [](const Map& map) { return loadRgba(map.path); });
            for (size_t i = 0; i < current.size(); ++i)
            {
                if (!images[i])
                    return std::unexpected(std::move(images[i].error()));
                const auto& map = current[i];
                EX_ASSIGN(*map.destination, upload(*images[i], map.srgb));
                (*map.destination)->repeat = true;
            }
            maps = maps.subspan(current.size());
        }
        return {};
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
