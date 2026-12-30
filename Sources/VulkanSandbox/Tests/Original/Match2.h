#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Models.h"
#include "SandboxCommon/Games/Match2.h"
#include "SandboxCommon/Games/RandomSeed.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class Match2App final : public RasterLesson
    {
      public:
        Match2App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1920, 980};
        }

      private:
        using Game = Sandbox::Games::Match2;
        Game game;
        std::mt19937 random{Sandbox::Games::RandomSeed()};
        IndexedMesh card;
        Buffer* cameraBuffer{};
        Pass<ObjectData> program{solid()};

        Status prepareSample() override
        {
            encodedOutput = true;
            clearColor(22 / 255.f, 97 / 255.f, 14 / 255.f, 1);
            EX_ASSIGN(cameraBuffer, frameStorage(sizeof(CameraData)));
            std::vector<Geometry> shapes;
            EX_ASSIGN(shapes, loadShapes("Models/card.obj", 1));
            EX_TRY(card.init(upload(shapes[0].vertices), upload(shapes[0].indices)));
            if (_visualTest)
                random.seed(42);
            game.Deal(random);
            return {};
        }

        static float fit(vec2 size)
        {
            return std::min({1.f, size.x / 1920.f, size.y / 980.f});
        }

        void update(float dt) override
        {
            const auto& io = ImGui::GetIO();
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
                game.Deal(random);
            else if (game.Busy())
                game.Update(dt);
            else if (!io.WantCaptureMouse && ImGui::IsMouseClicked(0))
            {
                const vec2 size(io.DisplaySize.x, io.DisplaySize.y);
                const vec2 mouse =
                    (vec2(io.MousePos.x, io.MousePos.y) - size * .5f) * vec2(1, -1) / fit(size);
                for (int i = 0; i < Game::count; ++i)
                {
                    const vec2 offset = abs(mouse - Game::Center(i));
                    if (offset.x <= 65 && offset.y <= 97.5f && game.Pick(i))
                        break;
                }
            }
            const auto text = "Pairs: " + std::to_string(game.Pairs()) + "/" +
                              std::to_string(Game::pairCount) + "    Space: restart";
            ImGui::GetForegroundDrawList()->AddText({12, 12}, IM_COL32_WHITE, text.c_str());
        }

        Status drawSample() override
        {
            const vec2 size(width(), height());
            const float zoom = fit(size);
            CameraData data{mat4(1), glm::orthoRH(0.f, size.x, 0.f, size.y, -1.f, 1.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            EX_TRY(start());
            use(program);
            select(card.mesh);
            for (int i = 0; i < Game::count; ++i)
            {
                const auto& item = game.Cards()[i];
                if (item.removed)
                    continue;
                mat4 model = translate(mat4(1), vec3(size * .5f + Game::Center(i) * zoom, 0));
                model = scale(model, vec3(Game::cardScale * zoom, Game::cardScale * zoom, 1));
                program.params.model = rotate(model, item.Angle(), vec3(0, 1, 0));
                program.params.albedo = vec4(game.Color(item), 1);
                EX_TRY(indexed(card.count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
