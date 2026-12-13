#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Geometry.h"
#include <glm/gtc/noise.hpp>
#include <chrono>
#include <random>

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
        struct Tile
        {
            vec2 position;
            Texture* image;
        };
        std::array<Tile, 36> tiles{};
        vec2 pan{};
        IndexedMesh tile;
        Buffer* cameraBuffer{};
        Pass<ObjectData> program{textured()};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(.5f, .5f, .5f, 1);
            program.program.blend = Blend::Alpha;
            EX_ASSIGN(cameraBuffer, frameStorage(sizeof(CameraData)));
            Texture *dirt{}, *snow{};
            EX_ASSIGN(dirt, loadMap("Textures/Isometric/dirt.png", false));
            EX_ASSIGN(snow, loadMap("Textures/Isometric/snow.png", false));
            dirt->nearest = snow->nearest = true;
            const float hw = dirt->extent.width * .5f, hh = dirt->extent.height * .5f;
            const auto data = rectangle(hw, hh);
            EX_TRY(tile.init(upload(data.vertices), upload(data.indices), true));
            std::mt19937 rng(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()));
            const float seed = std::uniform_real_distribution<float>(1, 10)(rng);
            for (int row = 0; row < 6; ++row)
                for (int col = 0; col < 6; ++col)
                {
                    const float noise = glm::simplex(vec3(row * .2f, col * .2f, seed));
                    tiles[row * 6 + col] = {{(row + col - 5) * hw, (row - col) * hh},
                                            noise <= -.5f ? snow : dirt};
                }
            return {};
        }

        void update(float dt) override
        {
            const auto* key = getKeys();
            pan += vec2(key[GLFW_KEY_A] - key[GLFW_KEY_D], key[GLFW_KEY_W] - key[GLFW_KEY_S]) * (125.f * dt);
        }

        Result<> drawSample() override
        {
            const vec2 size(width(), height());
            CameraData data{translate(mat4(1), vec3(size * .5f + pan, 0)),
                            glm::orthoRH(0.f, size.x, size.y, 0.f, -1.f, 1.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            start(false);
            use(program);
            select(tile.mesh);
            for (const auto& cell : tiles)
            {
                program.params.model = translate(mat4(1), vec3(cell.position, 0));
                bindings.textures[0] = cell.image;
                EX_TRY(indexed(tile.count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
