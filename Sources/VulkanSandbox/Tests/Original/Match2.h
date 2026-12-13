#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Models.h"
#include <chrono>
#include <random>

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
        struct Card
        {
            int pair{};
            float progress{};
            bool removed{};
        };
        enum class Phase
        {
            Ready,
            Opening,
            Closing
        };
        std::array<Card, 52> cards;
        std::array<vec3, 26> colors;
        std::mt19937 random{uint32_t(std::chrono::steady_clock::now().time_since_epoch().count())};
        IndexedMesh card;
        Buffer* cameraBuffer{};
        Pass<ObjectData> program{solid()};
        Phase phase{};
        int first = -1, current = -1, pairs{};

        void reset()
        {
            phase = Phase::Ready;
            first = current = -1;
            pairs = 0;
            for (int i = 0; i < int(cards.size()); ++i)
                cards[i] = {i / 2};
            std::shuffle(cards.begin(), cards.end(), random);
            std::uniform_real_distribution<float> channel(0, 1);
            for (auto& rgb : colors)
                rgb = {channel(random), channel(random), channel(random)};
        }

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(22 / 255.f, 97 / 255.f, 14 / 255.f, 1);
            EX_ASSIGN(cameraBuffer, frameStorage(sizeof(CameraData)));
            std::vector<Geometry> shapes;
            EX_ASSIGN(shapes, loadShapes("Models/card.obj", 1));
            EX_TRY(card.init(upload(shapes[0].vertices), upload(shapes[0].indices)));
            reset();
            return {};
        }

        static vec2 center(int i)
        {
            return {(i % 13 - 6) * 145.5f, (i / 13 - 1.5f) * 212.f};
        }

        static float fit(vec2 size)
        {
            return std::min({1.f, size.x / 1920.f, size.y / 980.f});
        }

        void animate(float dt)
        {
            auto& next = cards[current];
            if (phase == Phase::Closing)
            {
                cards[first].progress = next.progress = std::max(0.f, next.progress - dt);
                if (next.progress == 0)
                {
                    first = current = -1;
                    phase = Phase::Ready;
                }
                return;
            }

            next.progress = std::min(1.f, next.progress + dt);
            if (next.progress < 1)
                return;
            if (first < 0)
                first = current;
            else if (cards[first].pair == next.pair)
            {
                cards[first].removed = next.removed = true;
                first = -1;
                ++pairs;
            }
            else
            {
                phase = Phase::Closing;
                return;
            }
            current = -1;
            phase = Phase::Ready;
        }

        void update(float dt) override
        {
            const auto& io = ImGui::GetIO();
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
                reset();
            else if (phase != Phase::Ready)
                animate(dt);
            else if (!io.WantCaptureMouse && ImGui::IsMouseClicked(0))
            {
                const vec2 size(io.DisplaySize.x, io.DisplaySize.y);
                const vec2 mouse =
                    (vec2(io.MousePos.x, io.MousePos.y) - size * .5f) * vec2(1, -1) / fit(size);
                for (int i = 0; i < int(cards.size()); ++i)
                {
                    const vec2 offset = abs(mouse - center(i));
                    if (!cards[i].removed && i != first && offset.x <= 65 && offset.y <= 97.5f)
                    {
                        current = i;
                        phase = Phase::Opening;
                        break;
                    }
                }
            }
            const auto text = "Pairs: " + std::to_string(pairs) + "/26    Space: restart";
            ImGui::GetForegroundDrawList()->AddText({12, 12}, IM_COL32_WHITE, text.c_str());
        }

        Result<> drawSample() override
        {
            const vec2 size(width(), height());
            const float zoom = fit(size);
            CameraData data{mat4(1), glm::orthoRH(0.f, size.x, 0.f, size.y, -1.f, 1.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            start();
            use(program);
            select(card.mesh);
            for (int i = 0; i < int(cards.size()); ++i)
            {
                const auto& item = cards[i];
                if (item.removed)
                    continue;
                mat4 model = translate(mat4(1), vec3(size * .5f + center(i) * zoom, 0));
                model = scale(model, vec3(130 * zoom, 130 * zoom, 1));
                const float angle = glm::smoothstep(0.f, 1.f, item.progress) * radians(180.f);
                program.params.model = rotate(model, angle, vec3(0, 1, 0));
                program.params.albedo =
                    item.progress > .5f ? vec4(colors[item.pair], 1) : vec4(249 / 255.f, 122 / 255.f, 0, 1);
                EX_TRY(indexed(card.count));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
