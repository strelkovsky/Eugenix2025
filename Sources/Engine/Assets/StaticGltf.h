#pragma once

#include "Assimp.h"
#include "DecodedImage.h"
#include "Engine/Geometry/Primitives.h"
#include <assimp/GltfMaterial.h>
#include <algorithm>
#include <charconv>
#include <climits>
#include <cctype>
#include <map>
#include <optional>

namespace Eugenix::Assets::Gltf
{
    // All imported data is owned by the scene. Indices survive destruction of the Assimp importer.
    struct Map
    {
        std::optional<size_t> image;
        bool repeat = true;
    };

    struct Material
    {
        Map baseColor, normal, metallicRoughness, emission, occlusion;
        glm::vec4 color{1.f};
        glm::vec3 emissive{0.f};
        float metallic = 1.f, roughness = 1.f, normalScale = 1.f, occlusionStrength = 1.f;
        float cutoff = -1.f; // OPAQUE ignores the texture's alpha channel.
        bool doubleSided{}, blend{};
    };

    struct Node
    {
        std::string name;
        std::optional<size_t> parent;
        glm::mat4 local, world;
    };

    struct Instance
    {
        size_t node, mesh, material;
    };

    struct Scene
    {
        std::vector<Geometry::MeshData> meshes;
        std::vector<Material> materials;
        std::vector<ImageData> images;
        std::vector<Node> nodes;
        std::vector<Instance> instances;
    };

    using Status = std::expected<void, std::string>;

    namespace Detail
    {
        inline std::expected<ImageData, std::string> Decode(const aiScene& source,
                                                            const std::filesystem::path& directory,
                                                            const std::string& name)
        {
            if (const auto* texture = source.GetEmbeddedTexture(name.c_str()))
            {
                // glTF embeds the encoded image, mWidth is its byte length.
                if (texture->mHeight || !texture->pcData || texture->mWidth > INT_MAX)
                    return std::unexpected("Unsupported embedded glTF image " + name);

                ImageData result;
                result.pixels.reset(stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(texture->pcData),
                    int(texture->mWidth), &result.width, &result.height, &result.channels, STBI_rgb_alpha));
                if (!result.pixels)
                    return std::unexpected("Cannot decode embedded glTF image " + name);
                result.channels = 4;
                return result;
            }
            // Assimp resolves the buffer URI but can preserve percent escapes in image URIs.
            std::string file;
            for (size_t i = 0; i < name.size(); ++i)
            {
                if (name[i] == '%' && i + 2 < name.size())
                {
                    const auto* begin = name.data() + i + 1;
                    unsigned byte{};
                    const auto parsed = std::from_chars(begin, begin + 2, byte, 16);
                    if (parsed.ec == std::errc{} && parsed.ptr == begin + 2)
                    {
                        if (!byte)
                            return std::unexpected("Invalid NUL in glTF URI");
                        file.push_back(char(byte));
                        i += 2;
                        continue;
                    }
                }
                file.push_back(name[i]);
            }
            return LoadImage(directory / file, ImageChannels::RGBA);
        }

        struct Images
        {
            const aiScene& source;
            std::filesystem::path directory;
            std::vector<ImageData>& images;
            std::map<std::string, size_t> loaded;

            Status read(const aiMaterial& material, aiTextureType type, Map& map)
            {
                if (!material.GetTextureCount(type))
                    return {};

                aiString path;
                unsigned uv{};
                aiTextureMapMode modes[3]{};
                if (material.GetTexture(type, 0, &path, nullptr, &uv, nullptr, nullptr, modes) != AI_SUCCESS ||
                    !path.length)
                    return std::unexpected("Invalid glTF texture reference");
                if (uv != 0)
                    return std::unexpected("Only TEXCOORD_0 is supported for " + std::string(path.C_Str()));

                map.repeat = modes[0] != aiTextureMapMode_Clamp || modes[1] != aiTextureMapMode_Clamp;
                const std::string key(path.C_Str());
                auto [it, added] = loaded.try_emplace(key, images.size());
                if (added)
                {
                    auto result = Decode(source, directory, key);
                    if (!result)
                        return std::unexpected(result.error());
                    images.push_back(std::move(*result));
                }
                map.image = it->second;
                return {};
            }

            Status readMaterial(const aiMaterial& src, Material& material)
            {
                aiString mode;
                src.Get(AI_MATKEY_GLTF_ALPHAMODE, mode);
                material.blend = mode == aiString("BLEND");
                if (mode == aiString("MASK"))
                {
                    material.cutoff = .5f;
                    src.Get(AI_MATKEY_GLTF_ALPHACUTOFF, material.cutoff);
                }

                aiColor4D color(1, 1, 1, 1);
                aiColor3D emission(0, 0, 0);
                float intensity = 1.f;
                int twoSided{};
                src.Get(AI_MATKEY_BASE_COLOR, color);
                src.Get(AI_MATKEY_COLOR_EMISSIVE, emission);
                src.Get(AI_MATKEY_EMISSIVE_INTENSITY, intensity);
                src.Get(AI_MATKEY_TWOSIDED, twoSided);
                material.color = {color.r, color.g, color.b, color.a};
                material.emissive = glm::vec3(emission.r, emission.g, emission.b) * intensity;
                material.doubleSided = twoSided != 0;
                src.Get(AI_MATKEY_METALLIC_FACTOR, material.metallic);
                src.Get(AI_MATKEY_ROUGHNESS_FACTOR, material.roughness);
                src.Get(AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), material.normalScale);
                src.Get(AI_MATKEY_GLTF_TEXTURE_STRENGTH(aiTextureType_LIGHTMAP, 0), material.occlusionStrength);

                if (auto result = read(src, aiTextureType_BASE_COLOR, material.baseColor); !result)
                    return result;
                if (auto result = read(src, aiTextureType_NORMALS, material.normal); !result)
                    return result;
                if (auto result = read(src, aiTextureType_METALNESS, material.metallicRoughness); !result)
                    return result;
                if (auto result = read(src, aiTextureType_EMISSIVE, material.emission); !result)
                    return result;
                return read(src, aiTextureType_LIGHTMAP, material.occlusion);
            }
        };
    }

    [[nodiscard]] inline std::expected<Scene, std::string> Load(const std::filesystem::path& path)
    {
        auto extension = path.extension().string();
        std::ranges::transform(extension, extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        if (extension != ".gltf" && extension != ".glb")
            return std::unexpected("Expected .gltf or .glb");

        Assimp::Importer importer;
        // Assimp inverts glTF V on import. Flip it back for top-to-bottom image uploads.
        constexpr unsigned flags = aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_GenSmoothNormals;
        auto imported = ReadScene(importer, path, flags);
        if (!imported)
            return std::unexpected(imported.error());

        const auto& source = **imported;
        Scene result;
        Detail::Images images{source, path.parent_path(), result.images};
        std::vector<std::optional<size_t>> meshes(source.mNumMeshes), materials(source.mNumMaterials);
        struct Pending
        {
            const aiNode* node;
            std::optional<size_t> parent;
        };
        std::vector<Pending> pending{{source.mRootNode, std::nullopt}};
        while (!pending.empty())
        {
            const auto [node, parent] = pending.back();
            pending.pop_back();
            const auto index = result.nodes.size();
            const auto local = ToMatrix(node->mTransformation);
            result.nodes.push_back({node->mName.C_Str(), parent, local,
                                    parent ? result.nodes[*parent].world * local : local});

            for (unsigned i = 0; i < node->mNumMeshes; ++i)
            {
                const auto id = node->mMeshes[i];
                if (id >= source.mNumMeshes)
                    return std::unexpected("Invalid glTF mesh reference");
                const auto& mesh = *source.mMeshes[id];
                const auto mat = mesh.mMaterialIndex;
                if (!materials[mat])
                {
                    materials[mat] = result.materials.size();
                    auto& material = result.materials.emplace_back();
                    if (auto read = images.readMaterial(*source.mMaterials[mat], material); !read)
                        return std::unexpected("Material " + std::to_string(mat) + ": " + read.error());
                }
                if (!meshes[id])
                {
                    if (mesh.HasBones() || mesh.mNumAnimMeshes)
                        return std::unexpected("Static glTF import does not support skinning or morph targets");
                    meshes[id] = result.meshes.size();
                    auto& data = result.meshes.emplace_back();
                    AppendMesh(mesh, data.vertices, data.indices, [](const MeshVertex& v)
                               { return Geometry::Vertex{v.position, v.normal, v.uv, {}}; });
                }
                result.instances.push_back({index, *meshes[id], *materials[mat]});
            }

            for (unsigned i = node->mNumChildren; i > 0; --i)
                pending.push_back({node->mChildren[i - 1], index});
        }

        if (result.instances.empty())
            return std::unexpected("No static mesh instances in glTF");
        return result;
    }
} // namespace Eugenix::Assets::Gltf
