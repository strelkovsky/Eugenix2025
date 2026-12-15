#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Engine/Assets/Assimp.h"
#include "Engine/Geometry/MeshBounds.h"
#include "Engine/Geometry/MeshOptimizer.h"
#include "Engine/Geometry/MeshLod.h"
#include <assimp/config.h>
#include <cstdlib>
#include <execution>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    inline std::string environment(const char* key)
    {
        char* value{};
        size_t length{};
        if (_dupenv_s(&value, &length, key) != 0 || !value)
            return {};

        std::string result(value);
        std::free(value);
        return result;
    }

    inline fs::path directory()
    {
        const auto overridePath = environment("EUGENIX_BISTRO");
        if (!overridePath.empty())
            return overridePath;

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
        bool foliage{}, glass{}, doubleSided{};
    };

    struct Part
    {
        uint32_t material, first, count;
        Math::BoundingBox bounds;
        uint32_t primitiveStart{}, primitiveCount{1};
        Geometry::MeshLods lods{};
    };

    struct Model
    {
        Geometry::MeshOptimization optimization = Geometry::MeshOptimization::CacheAndFetch;
        Geometry::MeshOptimizationStats stats;
        std::vector<Assets::MeshVertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<Part> primitives, groups;
        std::array<std::vector<uint32_t>, std::tuple_size_v<Geometry::MeshLods>> lodIndices;
        std::vector<Material> materials;
    };

    struct Map
    {
        fs::path path;
        bool srgb;
        Texture** destination;
    };

    // Keep Assimp's depth-first draw order within each material, including repeated node references.
    using MaterialMeshes = std::vector<std::vector<const aiMesh*>>;

    inline Result<> collectMeshes(const aiScene& scene, const aiNode& node, MaterialMeshes& groups)
    {
        for (unsigned i = 0; i < node.mNumMeshes; ++i)
        {
            if (node.mMeshes[i] >= scene.mNumMeshes)
                return fail(ErrorKind::Asset, "Invalid Bistro mesh reference");

            const auto* mesh = scene.mMeshes[node.mMeshes[i]];
            groups[mesh->mMaterialIndex].push_back(mesh);
        }

        for (unsigned i = 0; i < node.mNumChildren; ++i)
            EX_TRY(collectMeshes(scene, *node.mChildren[i], groups));
        return {};
    }

    inline Result<> appendGroup(Model& model, uint32_t material, const std::vector<const aiMesh*>& meshes)
    {
        const auto primitiveStart = uint32_t(model.primitives.size());
        const auto groupStart = uint32_t(model.indices.size());
        std::optional<Geometry::MeshBounds> groupBounds;
        for (const auto* mesh : meshes)
        {
            const auto base = uint32_t(model.vertices.size());
            const auto first = uint32_t(model.indices.size());
            Assets::AppendMesh(*mesh, model.vertices, model.indices, [](auto v) { return v; });

            // A primitive owns its vertex range here. Optimize before converting to global indices
            // so reordering never crosses a culling or material boundary.
            const auto used = Geometry::OptimizeMesh(std::span(model.vertices).subspan(base),
                                                     std::span(model.indices).subspan(first),
                                                     model.optimization, &model.stats);
            if (!used)
                return fail(ErrorKind::Asset, used.error());
            model.vertices.resize(base + *used);

            Geometry::MeshLods lods{};
            const auto generated = Geometry::GenerateLods(
                std::span<const Assets::MeshVertex>(model.vertices).subspan(base),
                std::span(model.indices).subspan(first),
                model.optimization != Geometry::MeshOptimization::Disabled,
                [&](size_t i, std::span<const uint32_t> indices, float error)
                {
                    auto& dst = model.lodIndices[i];
                    lods[i] = {uint32_t(dst.size()), uint32_t(indices.size()), error};
                    for (auto index : indices)
                        dst.push_back(index + base);
                });
            if (!generated)
                return fail(ErrorKind::Asset, generated.error());

            // Absolute indices let one indexed draw span adjacent primitives without repacking each frame.
            for (auto& index : std::span(model.indices).subspan(first))
                index += base;

            const auto bounds = Geometry::ComputeBounds(std::span(model.vertices).subspan(base),
                                                        &Assets::MeshVertex::position);
            if (!bounds)
                return fail(ErrorKind::Asset, "Invalid Bistro primitive bounds");

            model.primitives.push_back({material, first, mesh->mNumFaces * 3, bounds->box,
                                        uint32_t(model.primitives.size()), 1, lods});
            groupBounds = groupBounds ? Geometry::MergeBounds(*groupBounds, *bounds) : bounds;
            if (!groupBounds)
                return fail(ErrorKind::Asset, "Invalid Bistro group bounds");
        }

        const auto count = uint32_t(model.indices.size()) - groupStart;
        model.groups.push_back({material, groupStart, count, groupBounds->box, primitiveStart,
                                uint32_t(meshes.size())});
        return {};
    }

    // Keep LOD0 contiguous for shadows, the reflection probe and the reference run.
    // Pack the other levels in primitive order so adjacent draws can still merge.
    inline Result<> packLods(Model& model)
    {
        size_t total = model.indices.size();
        for (const auto& indices : model.lodIndices)
            total += indices.size();
        if (total > UINT32_MAX)
            return fail(ErrorKind::Asset, "Bistro LOD index buffer too large");

        model.indices.reserve(total);
        for (size_t i = 0; i < model.lodIndices.size(); ++i)
        {
            const auto offset = uint32_t(model.indices.size());
            auto& indices = model.lodIndices[i];
            for (auto& part : model.primitives)
                if (part.lods[i].count)
                    part.lods[i].first += offset;
            model.indices.insert(model.indices.end(), indices.begin(), indices.end());
            std::vector<uint32_t>().swap(indices);
        }
        return {};
    }

    inline Result<> read(const fs::path& directory, Model& model, std::vector<Map>& maps)
    {
        Assimp::Importer importer;
        // PreTransformVertices still bakes the node transforms, but must not merge distant meshes.
        importer.SetPropertyBool(AI_CONFIG_PP_PTV_KEEP_HIERARCHY, true);
        auto imported = Assets::ReadScene(importer, directory / "bistro.gltf", Assets::StaticGltfFlags);
        if (!imported)
            return fail(ErrorKind::Asset, imported.error() + ". Set EUGENIX_BISTRO to the Bistro directory.");
        const auto& scene = **imported;
        model.materials.resize(scene.mNumMaterials);
        MaterialMeshes groups(scene.mNumMaterials);
        EX_TRY(collectMeshes(scene, *scene.mRootNode, groups));
        size_t vertexCount = 0, indexCount = 0;
        for (const auto& group : groups)
        {
            for (const auto* mesh : group)
            {
                vertexCount += mesh->mNumVertices;
                indexCount += 3ull * mesh->mNumFaces;
            }
        }
        if (!indexCount || vertexCount > UINT32_MAX || indexCount > UINT32_MAX)
            return fail(ErrorKind::Asset, "Invalid Bistro geometry size");

        model.vertices.reserve(vertexCount);
        model.indices.reserve(indexCount);
        model.primitives.reserve(scene.mNumMeshes);
        model.groups.reserve(groups.size());
        for (unsigned i = 0; i < scene.mNumMaterials; ++i)
        {
            if (groups[i].empty())
                continue;
            EX_TRY(appendGroup(model, i, groups[i]));

            const auto& source = *scene.mMaterials[i];
            auto& target = model.materials[i];
            const std::string name = source.GetName().C_Str();
            int twoSided{};
            source.Get(AI_MATKEY_TWOSIDED, twoSided);
            target.doubleSided = twoSided != 0;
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
