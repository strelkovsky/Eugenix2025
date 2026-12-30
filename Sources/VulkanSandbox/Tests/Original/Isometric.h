#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Geometry.h"
#include "SandboxCommon/Games/Isometric.h"
#include "SandboxCommon/Games/RandomSeed.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class IsometricApp final : public RasterLesson
    {
      public:
        IsometricApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1920, 980};
        }

      private:
        using Map = Sandbox::Games::IsometricMap;
        Map map;
        Texture *dirt{}, *snow{};
        vec2 origin{};
        vec2 pan{};
        IndexedMesh tile;
        Buffer* cameraBuffer{};
        Pass<ObjectData> program{textured()};

        Status prepareSample() override
        {
            encodedOutput = true;
            clearColor(.5f, .5f, .5f, 1);
            program.program.blend = Blend::Alpha;
            EX_ASSIGN(cameraBuffer, frameStorage(sizeof(CameraData)));
            EX_ASSIGN(dirt, loadMap("Textures/Isometric/dirt.png", false));
            EX_ASSIGN(snow, loadMap("Textures/Isometric/snow.png", false));
            dirt->nearest = snow->nearest = true;
            const float hw = dirt->extent.width * .5f, hh = dirt->extent.height * .5f;
            const auto data = rectangle(hw, hh);
            EX_TRY(tile.init(upload(data.vertices), upload(data.indices), true));
            map.Generate(hw, hh, _visualTest ? 42u : Sandbox::Games::RandomSeed());
            origin = {-(Map::side - 1) * hw, 0.0f};
            return {};
        }

        void update(float dt) override
        {
            const auto* key = getKeys();
            pan += vec2(key[GLFW_KEY_A] - key[GLFW_KEY_D], key[GLFW_KEY_W] - key[GLFW_KEY_S]) * (Map::panSpeed * dt);
            if (_cameraRecorder.active())
            {
                Eugenix::Scene::Camera offset(vec3(pan, 0));
                _cameraRecorder.apply(offset);
                pan = vec2(offset.Position());
            }
        }

        Status drawSample() override
        {
            const vec2 size(width(), height());
            CameraData data{translate(mat4(1), vec3(size * .5f + pan, 0)),
                            glm::orthoRH(0.f, size.x, size.y, 0.f, -1.f, 1.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            EX_TRY(start(false));
            use(program);
            select(tile.mesh);
            for (const auto& cell : map.tiles)
            {
                program.params.model = translate(mat4(1), vec3(cell.position + origin, 0));
                bindings.textures[0] = cell.terrain == Map::Terrain::Snow ? snow : dirt;
                EX_TRY(indexed(tile.count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
