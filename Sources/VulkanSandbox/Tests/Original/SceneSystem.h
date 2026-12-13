#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Json.h"
#include "Models.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class SceneSystemApp final : public RasterLesson
    {
      public:
        SceneSystemApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        FlyCamera eye;
        IndexedMesh block, ground;
        Texture* sky{};
        Pass<ObjectData> program{{"simple_pos_transform.vert", "simple_pos_transform.frag"}};
        struct Object
        {
            const IndexedMesh* shape;
            mat4 model;
        };
        std::vector<Object> objects;

        Result<> prepareSample() override
        {
            encodedOutput = true;
            EX_ASSIGN(eye.buffer, frameStorage(sizeof(CameraData)));
            json11::Json doc;
            EX_ASSIGN(doc, readConfig("Scenes/TestScene.json"));
            if (doc["skybox"].array_items().size() != 6 || doc["objects"].array_items().empty())
                return fail(ErrorKind::Asset, "TestScene requires six cubemap faces and a list of objects");
            std::array<fs::path, 6> paths;
            for (size_t i = 0; i < paths.size(); ++i)
                paths[i] = doc["skybox"][i].string_value();
            SkyFaces faces;
            EX_TRY(faces.load(paths));
            EX_ASSIGN(sky, texture({faces.side, faces.side}, VK_FORMAT_R8G8B8A8_UNORM, 6));
            EX_TRY(queueUpload(sky, faces.bytes.data(), faces.bytes.size()));

            const auto data = cubeGeometry();
            EX_TRY(block.init(upload(data.vertices), upload(data.indices)));
            for (const auto& item : doc["objects"].array_items())
            {
                const auto& prefab = doc["prefabs"][item["prefab"].string_value()];
                auto field = [&](const char* key) -> const json11::Json&
                { return item[key].is_null() ? prefab[key] : item[key]; };
                const auto& geometry = field("geometry").string_value();
                if (geometry.empty())
                    return fail(ErrorKind::Asset, "Missing geometry in TestScene");
                // TestScene only ships the plane OBJ. Its other prefabs use the original cube proxy.
                const bool isPlane = geometry == "Models/plane.obj";
                if (isPlane && !ground.count)
                {
                    std::vector<Geometry> shapes;
                    EX_ASSIGN(shapes, loadShapes(geometry, 1));
                    EX_TRY(ground.init(upload(shapes[0].vertices), upload(shapes[0].indices)));
                }
                const auto& p = field("position");
                vec3 position(p[0].number_value(), p[1].number_value(), p[2].number_value());
                objects.push_back({isPlane ? &ground : &block, world(position, {.5f, .5f, .75f})});
            }
            return {};
        }

        void update(float dt) override
        {
            eye.camera.keyControl(getKeys(), dt);
            eye.camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {
            EX_TRY(eye.apply(bindings, scene, extent));
            start();
            EX_TRY(fullscreen("sky.frag", {.cube = sky}));
            use(program);
            for (const auto& object : objects)
            {
                program.params.model = object.model;
                select(object.shape->mesh);
                EX_TRY(indexed(object.shape->count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
