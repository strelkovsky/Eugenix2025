#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Models.h"
#include <tiny_obj_loader.h>

namespace Eugenix::Vulkan::Tutorial::Original
{
    template <bool Tiny> class LoaderApp final : public RasterLesson
    {
      public:
        LoaderApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct Part
        {
            IndexedMesh shape;
            mat4 model{1};
            Texture *diffuse{}, *specular{}, *normal{};
        };
        std::vector<Part> parts;
        std::map<fs::path, Texture*> maps;
        FlyCamera eye{{0, 1, Tiny ? 1.5f : 2.5f}, Tiny ? -20.f : -3.f};
        Pass<ObjectData> program{textured()};
        int channel{};

        Result<Texture*> imageMap(const fs::path& path)
        {
            auto& image = maps[path];
            if (!image)
            {
                EX_ASSIGN(image, loadMap(path, false, true));
                image->repeat = true;
            }
            return image;
        }

        Result<> add(const Geometry& data, const mat4& model, const fs::path& path)
        {
            auto& part = parts.emplace_back();
            part.model = model;
            EX_TRY(part.shape.init(upload(data.vertices), upload(data.indices), true));
            EX_ASSIGN(part.diffuse, imageMap(path));
            return {};
        }

        Result<> tinyModel(const fs::path& path, const mat4& model, const fs::path& overrideMap = {})
        {
            tinyobj::ObjReader reader;
            tinyobj::ObjReaderConfig config;
            config.mtl_search_path = path.parent_path().string();
            if (!reader.ParseFromFile(path.string(), config) || reader.GetShapes().empty())
                return fail(ErrorKind::Asset, path.string() + ": " + reader.Error());
            const auto& attributes = reader.GetAttrib();
            const auto& materials = reader.GetMaterials();
            std::map<int, Geometry> groups;
            for (const auto& shape : reader.GetShapes())
            {
                const auto& mesh = shape.mesh;
                for (size_t i = 0; i < mesh.indices.size(); ++i)
                {
                    const auto& index = mesh.indices[i];
                    const size_t p = size_t(index.vertex_index) * 3, uv = size_t(index.texcoord_index) * 2;
                    if (p + 2 >= attributes.vertices.size() || uv + 1 >= attributes.texcoords.size())
                        return fail(ErrorKind::Asset, "Missing OBJ position or UV in " + path.string());
                    auto& group = groups[mesh.material_ids[i / 3]];
                    group.indices.push_back(uint32_t(group.vertices.size()));
                    group.vertices.push_back(
                        {{attributes.vertices[p], attributes.vertices[p + 1], attributes.vertices[p + 2]},
                         {attributes.texcoords[uv], 1 - attributes.texcoords[uv + 1]}});
                }
            }
            for (const auto& [id, data] : groups)
            {
                auto map = overrideMap;
                if (map.empty())
                {
                    if (id < 0 || size_t(id) >= materials.size() || materials[id].diffuse_texname.empty())
                        return fail(ErrorKind::Asset, "Missing OBJ diffuse material in " + path.string());
                    map = path.parent_path() / materials[id].diffuse_texname;
                }
                EX_TRY(add(data, model, map));
            }
            return {};
        }

        Result<> assimpModel(const fs::path& path, const mat4& model)
        {
            Assimp::Importer importer;
            const auto* source = importer.ReadFile(path.string(), objFlags);
            if (!source || !source->mNumMeshes)
                return fail(ErrorKind::Asset, path.string() + ": " + importer.GetErrorString());
            for (unsigned i = 0; i < source->mNumMeshes; ++i)
            {
                const auto& mesh = *source->mMeshes[i];
                const auto& material = *source->mMaterials[mesh.mMaterialIndex];
                Geometry data;
                EX_ASSIGN(data, assimpGeometry(mesh));
                aiString file;
                if (material.GetTexture(aiTextureType_DIFFUSE, 0, &file) != AI_SUCCESS)
                    return fail(ErrorKind::Asset, "Missing diffuse map in " + path.string());
                EX_TRY(add(data, model, path.parent_path() / file.C_Str()));
                auto& part = parts.back();
                if (material.GetTexture(aiTextureType_SPECULAR, 0, &file) == AI_SUCCESS)
                    EX_ASSIGN(part.specular, imageMap(path.parent_path() / file.C_Str()));
                if (material.GetTexture(aiTextureType_NORMALS, 0, &file) == AI_SUCCESS ||
                    material.GetTexture(aiTextureType_HEIGHT, 0, &file) == AI_SUCCESS)
                    EX_ASSIGN(part.normal, imageMap(path.parent_path() / file.C_Str()));
            }
            return {};
        }

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(.5f, .5f, .5f, 1);
            EX_ASSIGN(eye.buffer, frameStorage(sizeof(CameraData)));
            const fs::path suit = "Models/nanosuit/nanosuit.obj";
            const mat4 model = world(vec3(0), vec3(.1f));
            if constexpr (Tiny)
            {
                EX_TRY(add(rectangle(1, 1), world({.5f, .2f, .4f}, vec3(.1f)), "Textures/stone03b.jpg"));
                EX_TRY(tinyModel(suit, model));
                EX_TRY(tinyModel("Models/plane.obj", world(vec3(0), {5, 1, 5}),
                                 "Models/box_terrain/textures/medieval_blocks_05_diff_4k.jpg"));
                EX_TRY(tinyModel("Models/box_terrain/box_terrain.obj", mat4(1)));
            }
            else
                EX_TRY(assimpModel(suit, model));
            return {};
        }

        void update(float dt) override
        {
            if (getKeys()[GLFW_KEY_F])
                eye.camera = Camera({0, 1, 2.5f}, {0, 1, 0}, -90, -3, 2, .1f);
            eye.camera.keyControl(getKeys(), dt);
            eye.camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawGui() override
        {
            if constexpr (!Tiny)
            {
                ImGui::Begin("Assimp");
                ImGui::Text("%zu meshes, %zu textures", parts.size(), maps.size());
                const char* names[] = {"Diffuse", "Specular", "Normal"};
                ImGui::Combo("Map", &channel, names, 3);
                ImGui::TextUnformatted("Missing maps use diffuse.");
                ImGui::End();
            }
            return {};
        }

        Result<> drawSample() override
        {
            EX_TRY(eye.apply(bindings, scene, extent));
            start();
            use(program);
            for (const auto& part : parts)
            {
                program.params.model = part.model;
                bindings.textures[0] = channel == 1 && part.specular ? part.specular
                                       : channel == 2 && part.normal ? part.normal
                                                                     : part.diffuse;
                select(part.shape.mesh);
                EX_TRY(indexed(part.shape.count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
