#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Dds.h"
#include "ShadowAlpha.h"
#include "IndexFilter.h"
#include "VertexRemap.h"
#include "Engine/Geometry/MeshBounds.h"
#include "Engine/Geometry/MeshOptimizer.h"
#include "Engine/Geometry/MeshLod.h"
#include <assimp/config.h>
#include <chrono>
#include <cstdlib>
#include <execution>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    inline std::string readEnvironment(const char* key)
    {
        char* value{};
        size_t length{};
        if (_dupenv_s(&value, &length, key) != 0 || !value)
            return {};

        std::string result(value);
        std::free(value);
        return result;
    }

    // Resolve the same defaults before device selection and during scene preparation.
    // Explicit overrides win. Never modify the process environment or other samples.
    inline std::string environment(const char* key)
    {
        auto value = readEnvironment(key);
        if (!value.empty())
            return value;

        struct Setting
        {
            std::string_view name;
            const char* value;
        };
        static constexpr Setting performance[] = {
            {"EUGENIX_BISTRO_SUBMISSION", "bindless"},
            {"EUGENIX_BISTRO_SHADING", "deferred"},
            {"EUGENIX_BISTRO_TEXTURES", "full"},
            {"EUGENIX_BISTRO_PACKING", "full"},
            {"EUGENIX_BISTRO_GEOMETRY_CACHE", "on"},
            {"EUGENIX_BISTRO_DESCRIPTOR_HEAP", "on"},
            {"EUGENIX_BISTRO_CULL_PROFILER", "off"},
            {"EUGENIX_BISTRO_PYRAMID", "spd"},
        };
        for (const auto& setting : performance)
            if (setting.name == key && readEnvironment("EUGENIX_BISTRO_PROFILE") == "performance")
                return setting.value;
        return {};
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
        float roughnessScale = 1.f;
        bool window{}, pavement{};
        Texture* depthMap{};
        float reliefMetres{};
        bool opaqueAlbedo{}; // Derived from the uploaded texture, never cached with geometry.
    };

    struct Part
    {
        uint32_t material, first, count;
        Math::BoundingBox bounds;
        uint32_t primitiveStart{}, primitiveCount{1};
        Geometry::MeshLods lods{};
        Math::BoundingSphere sphere{};
    };

    // Relative asset names only. Texture handles and upload destinations are resolved at runtime.
    struct MaterialMaps
    {
        std::string albedo, normal, properties, emission;
    };

    struct Model
    {
        Geometry::MeshOptimization optimization = Geometry::MeshOptimization::CacheAndFetch;
        Geometry::MeshOptimizationStats stats;
        IndexFilter filter = IndexFilter::Off;
        IndexFilterStats filtering;
        VertexRemap remap = VertexRemap::Off;
        VertexRemapStats remapping;
        Geometry::LodGeneration lodGeneration = Geometry::LodGeneration::Independent;
        Geometry::LodWeights lodWeights;
        double lodGenerationMs{}; // Fresh imports only, never persisted in the geometry cache.
        std::optional<VertexCodec> grid; // Cooking only. The cache stores the final position step.
        std::vector<Assets::MeshVertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<Part> primitives, groups;
        std::array<std::vector<uint32_t>, std::tuple_size_v<Geometry::MeshLods>> lodIndices;
        std::vector<Material> materials;
        std::vector<MaterialMaps> sources;
    };

    struct Map
    {
        fs::path path;
        VkFormat compressedFormat;
        Texture** destination;
        bool* opaqueAlbedo{};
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

    inline Result<> appendGroup(Model& model, uint32_t material, const std::vector<const aiMesh*>& meshes,
                                Geometry::LodErrorMode lodError)
    {
        const auto primitiveStart = uint32_t(model.primitives.size());
        const auto groupStart = uint32_t(model.indices.size());
        std::optional<Geometry::MeshBounds> groupBounds;
        for (const auto* mesh : meshes)
        {
            const auto base = uint32_t(model.vertices.size());
            const auto first = uint32_t(model.indices.size());
            Assets::AppendMesh(*mesh, model.vertices, model.indices, [](auto v) { return v; });

            const auto count = filterIndices(std::span(model.vertices).subspan(base),
                                             std::span(model.indices).subspan(first), model.filter,
                                             model.filtering, model.grid ? &*model.grid : nullptr);
            model.indices.resize(first + count);
            if (!count)
            {
                model.vertices.resize(base);
                continue;
            }

            const auto unique = remapVertices(std::span(model.vertices).subspan(base),
                                              std::span(model.indices).subspan(first), model.remap,
                                              model.remapping, model.grid ? &*model.grid : nullptr);
            if (!unique)
                return fail(ErrorKind::Asset, unique.error());
            model.vertices.resize(base + *unique);

            // A primitive owns its vertex range here. Optimize before converting to global indices
            // so reordering never crosses a culling or material boundary.
            const auto used = Geometry::OptimizeMesh(std::span(model.vertices).subspan(base),
                                                     std::span(model.indices).subspan(first),
                                                     model.optimization, &model.stats);
            if (!used)
                return fail(ErrorKind::Asset, used.error());
            model.vertices.resize(base + *used);

            Geometry::MeshLods lods{};
            const auto start = std::chrono::steady_clock::now();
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
                },
                lodError, model.lodGeneration, model.lodWeights);
            model.lodGenerationMs +=
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (!generated)
                return fail(ErrorKind::Asset, generated.error());

            // Absolute indices let one indexed draw span adjacent primitives without repacking each frame.
            for (auto& index : std::span(model.indices).subspan(first))
                index += base;

            // Cache-only and disabled optimization may retain unused vertices.
            const bool unused = count != mesh->mNumFaces * 3 &&
                                model.optimization != Geometry::MeshOptimization::CacheAndFetch;
            const auto bounds =
                unused ? Geometry::ComputeBounds(std::span(model.indices).subspan(first),
                                                 [&](uint32_t id) { return model.vertices[id].position; })
                       : Geometry::ComputeBounds(std::span(model.vertices).subspan(base),
                                                 &Assets::MeshVertex::position);
            if (!bounds)
                return fail(ErrorKind::Asset, "Invalid Bistro primitive bounds");

            model.primitives.push_back({material, first, uint32_t(count), bounds->box,
                                        uint32_t(model.primitives.size()), 1, lods});
            groupBounds = groupBounds ? Geometry::MergeBounds(*groupBounds, *bounds) : bounds;
            if (!groupBounds)
                return fail(ErrorKind::Asset, "Invalid Bistro group bounds");
        }

        const auto count = uint32_t(model.indices.size()) - groupStart;
        if (count)
            model.groups.push_back({material, groupStart, count, groupBounds->box, primitiveStart,
                                    uint32_t(model.primitives.size()) - primitiveStart});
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

    inline Result<> read(const fs::path& directory, Model& model, bool packVertices,
                         Geometry::LodErrorMode lodError)
    {
        Assimp::Importer importer;
        // PreTransformVertices still bakes the node transforms, but must not merge distant meshes.
        importer.SetPropertyBool(AI_CONFIG_PP_PTV_KEEP_HIERARCHY, true);
        auto imported = Assets::ReadScene(importer, directory / "bistro.gltf", Assets::StaticGltfFlags);
        if (!imported)
            return fail(ErrorKind::Asset, imported.error() + ". Set EUGENIX_BISTRO to the Bistro directory.");
        const auto& scene = **imported;
        model.materials.resize(scene.mNumMaterials);
        model.sources.resize(scene.mNumMaterials);
        MaterialMeshes groups(scene.mNumMaterials);
        EX_TRY(collectMeshes(scene, *scene.mRootNode, groups));
        // Freeze the grid before filtering so dropping a vertex cannot change quantization later.
        const bool freezeGrid = packVertices && (model.filter == IndexFilter::Position ||
                                                 model.remap == VertexRemap::Packed);
        vec3 maxAbs(0.f);
        size_t vertexCount = 0, indexCount = 0;
        for (const auto& group : groups)
        {
            for (const auto* mesh : group)
            {
                vertexCount += mesh->mNumVertices;
                indexCount += 3ull * mesh->mNumFaces;
                if (freezeGrid)
                {
                    for (unsigned i = 0; i < mesh->mNumVertices; ++i)
                    {
                        const auto& p = mesh->mVertices[i];
                        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                            return fail(ErrorKind::Asset, "Non-finite Bistro position");
                        maxAbs = glm::max(maxAbs, glm::abs(vec3(p.x, p.y, p.z)));
                    }
                }
            }
        }
        if (!indexCount || vertexCount > UINT32_MAX || indexCount > UINT32_MAX)
            return fail(ErrorKind::Asset, "Invalid Bistro geometry size");

        if (freezeGrid)
            model.grid.emplace(maxAbs);
        model.vertices.reserve(vertexCount);
        model.indices.reserve(indexCount);
        model.primitives.reserve(scene.mNumMeshes);
        model.groups.reserve(groups.size());
        for (unsigned i = 0; i < scene.mNumMaterials; ++i)
        {
            if (groups[i].empty())
                continue;
            const auto previous = model.groups.size();
            EX_TRY(appendGroup(model, i, groups[i], lodError));
            if (model.groups.size() == previous)
                continue;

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

            auto& files = model.sources[i];
            files.albedo = base.C_Str();
            files.normal = normal.C_Str();
            // The original Bistro specular maps retain roughness and metalness in G/B.
            aiString packed;
            if (source.GetTexture(aiTextureType_SPECULAR, 0, &packed) == AI_SUCCESS)
                files.properties = packed.C_Str();
            if (source.GetTexture(aiTextureType_EMISSIVE, 0, &emission) == AI_SUCCESS)
                files.emission = emission.C_Str();
        }
        if (model.groups.empty())
            return fail(ErrorKind::Asset, "Bistro index filtering removed all triangles");
        return {};
    }

    // The exported maps share a nearly universal roughness of 189/255. Keep their G/B
    // detail, but give a few identifiable finishes distinct perceptual roughness.
    inline float roughnessScale(std::string_view properties)
    {
        if (properties.contains("Pavement_Ground_Wet") || properties.contains("Pavement_Cobblestone_Wet"))
            return .36f;
        if (properties.contains("Wood_Polished") || properties.contains("Bistro_Main_Door"))
            return .48f;
        if (properties.contains("Black_Metal") || properties.contains("Streetlight_Metal") ||
            properties.contains("MASTER_Metal_") || properties.contains("Bollards_"))
            return .58f;
        if (properties.contains("Wood_Painted") || properties.contains("Roofing_Shingle_Green"))
            return .72f;
        return 1.f;
    }

    inline std::vector<Map> bindMaps(const fs::path& directory, Model& model)
    {
        std::vector<Map> maps;
        for (const auto& group : model.groups)
        {
            const auto& files = model.sources[group.material];
            auto& target = model.materials[group.material];
            maps.push_back({directory / files.albedo, VK_FORMAT_BC7_SRGB_BLOCK, &target.albedo,
                            &target.opaqueAlbedo});
            maps.push_back({directory / files.normal, VK_FORMAT_BC5_UNORM_BLOCK, &target.normal});
            target.roughnessScale = roughnessScale(files.properties);
            // Resolve after cache load too. Glass on the scooter and bottles stays unlit.
            target.pavement = files.albedo.contains("Pavement_");
            // Derive this after cache load as well. Smooth stone, covers and painted plaster stay flat.
            if (files.normal.contains("Pavement_Cobble"))
                target.reliefMetres = .032f;
            else if (files.normal.contains("Pavement_Brick") || files.normal.contains("MASTER_Brick_"))
                target.reliefMetres = .018f;
            else if (files.normal.contains("Pavement_Curbstones"))
                target.reliefMetres = .012f;
            target.window = files.albedo.contains("MASTER_Glass_Exterior") ||
                            files.albedo.contains("MASTER_Glass_Dirty") || files.albedo.contains("MASTER_Frosted_Glass");
            if (!files.properties.empty())
                maps.push_back({directory / files.properties, VK_FORMAT_BC7_UNORM_BLOCK, &target.properties});
            if (!files.emission.empty())
                maps.push_back({directory / files.emission, VK_FORMAT_BC7_SRGB_BLOCK, &target.emission});
        }
        return maps;
    }

    struct MapImage
    {
        ImageData rgba;
        DdsImage dds;
        VkFormat format{};
        bool fallback{}, opaque{};
    };

    struct TextureCache
    {
        fs::path scene, root;
        bool bc5{}, bc7{};
        std::vector<VkFormat> supported;
        uint32_t limit{};

        void setup(VkPhysicalDevice device, bool enabled)
        {
            const auto overridePath = environment("EUGENIX_BISTRO_DDS");
            root = overridePath.empty()
                       ? (fs::path(SANDBOX_ASSETS) / "../../Build/BistroTextures").lexically_normal()
                       : fs::path(overridePath);
            if (!enabled)
                return;
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(device, &props);
            limit = props.limits.maxImageDimension2D;
            constexpr auto required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            for (auto format :
                 {VK_FORMAT_BC5_UNORM_BLOCK, VK_FORMAT_BC7_UNORM_BLOCK, VK_FORMAT_BC7_SRGB_BLOCK})
            {
                VkFormatProperties features{};
                vkGetPhysicalDeviceFormatProperties(device, format, &features);
                if ((features.optimalTilingFeatures & required) == required)
                    supported.push_back(format);
            }
        }

        bool load(const Map& map, DdsImage& image) const
        {
            const auto fmt = map.compressedFormat;
            if (std::find(supported.begin(), supported.end(), fmt) == supported.end())
                return false;
            const auto folder = fmt == VK_FORMAT_BC5_UNORM_BLOCK  ? "BC5_UNORM"
                                : fmt == VK_FORMAT_BC7_SRGB_BLOCK ? "BC7_UNORM_SRGB"
                                                                  : "BC7_UNORM";
            auto path = root / folder / map.path.lexically_relative(scene);
            path.replace_extension(".dds");
            std::error_code ec;
            const auto cached = fs::last_write_time(path, ec);
            if (ec)
                return false;
            const auto source = fs::last_write_time(map.path, ec);
            return !ec && cached >= source && image.load(path, fmt, limit);
        }

        Result<MapImage> decode(const Map& map) const
        {
            MapImage image;
            if (map.compressedFormat == VK_FORMAT_BC5_UNORM_BLOCK ? bc5 : bc7)
            {
                if (load(map, image.dds))
                {
                    image.format = map.compressedFormat;
                    if (map.opaqueAlbedo)
                    {
                        const auto& dds = image.dds;
                        image.opaque = opaqueBc7(dds.blocks, dds.extent.width, dds.extent.height);
                    }
                    return image;
                }
                image.fallback = true;
            }
            image.format = map.compressedFormat == VK_FORMAT_BC7_SRGB_BLOCK ? VK_FORMAT_R8G8B8A8_SRGB
                                                                            : VK_FORMAT_R8G8B8A8_UNORM;
            EX_ASSIGN(image.rgba, loadRgba(map.path));
            if (map.opaqueAlbedo)
                image.opaque = opaqueRgba({image.rgba.pixels.get(), image.rgba.size()});
            return image;
        }
    };

    // Decode small batches on workers. Vulkan resource creation stays on the render thread.
    inline Result<> loadMaps(std::span<const Map> maps, const TextureCache& cache, auto upload)
    {
        constexpr size_t batch = 12;
        while (!maps.empty())
        {
            const auto current = maps.first(std::min(maps.size(), batch));
            std::array<Result<MapImage>, batch> images;
            std::transform(std::execution::par, current.begin(), current.end(), images.begin(),
                           [&cache](const Map& map) { return cache.decode(map); });
            for (size_t i = 0; i < current.size(); ++i)
            {
                if (!images[i])
                    return std::unexpected(std::move(images[i].error()));
                const auto& map = current[i];
                EX_ASSIGN(*map.destination, upload(*images[i], map.path));
                (*map.destination)->repeat = true;
                if (map.opaqueAlbedo)
                    *map.opaqueAlbedo = images[i]->opaque;
            }
            maps = maps.subspan(current.size());
        }
        return {};
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
