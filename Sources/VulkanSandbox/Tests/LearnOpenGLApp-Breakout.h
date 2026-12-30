#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/LearnOpenGL/Scene.h"
#include "SandboxCommon/Games/Breakout.h"
#include "SandboxCommon/Games/BreakoutSound.h"
#include "SandboxCommon/Imaging/Patterns.h"
namespace Eugenix::Vulkan::Tutorial
{
    namespace Breakout = Sandbox::Games::Breakout;

    class LearnOpenGLBreakoutApp final : public RasterLesson
    {
      public:
        LearnOpenGLBreakoutApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.demoteToHelper = true;
            _sprite.program.blend = Blend::Alpha;
        }

      private:
        struct alignas(16) SpriteParams
        {
            alignas(16) glm::vec4 rect{};
            alignas(16) glm::vec4 tint{};
            alignas(16) int circle{};
        };
        Pass<SpriteParams> _sprite{{"Breakout_sprite.vert", "Breakout_sprite.frag"}};
        struct alignas(16) ScreenParams
        {
            alignas(16) int effect{};
            alignas(16) float time{};
        };
        Pass<ScreenParams> _screen{{"Breakout_screen.vert", "Breakout_screen.frag"}};

      protected:
        Status prepareSample() override
        {
            EX_TRY(createTargets());
            EX_TRY(resetGame());
            return {};
        }

        void update(float deltaTime) override
        {
            _time += std::min(deltaTime, 0.1f);
            const float direction = float(getKeys()[GLFW_KEY_D] || getKeys()[GLFW_KEY_RIGHT]) -
                                    float(getKeys()[GLFW_KEY_A] || getKeys()[GLFW_KEY_LEFT]);
            _game.Update(deltaTime, direction, _settings.showParticles,
                         _settings.sound ? Breakout::PlayTone : nullptr);
        }

        Status drawSample() override
        {
            using namespace Breakout;
            if (width() <= 0 || height() <= 0)
                return {};

            clearColor(0.025f, 0.04f, 0.08f, 1.0f);
            EX_TRY(begin({_sceneTexture}));
            use(_sprite);

            bindings.textures[0] = _spriteTexture;

            select(_array);
            for (const auto& brick : _game.Bricks())
            {
                if (brick.alive)
                    EX_TRY(drawSprite(brick.position, brick.size, glm::vec4(brick.color, 1.0f)));
            }
            for (const auto& particle : _game.Particles())
            {
                EX_TRY(
                    drawSprite(particle.position, {7, 7}, {1.0f, 0.55f, 0.15f, particle.life / 0.5f}, true));
            }
            for (const auto& powerup : _game.Powerups())
            {
                if (powerup.active)
                    EX_TRY(drawSprite(powerup.position, {26, 14}, {0.2f, 1.0f, 0.45f, 1.0f}));
            }
            EX_TRY(drawSprite({_game.PaddleX(), paddleY}, {_game.PaddleWidth(), paddleHeight},
                              {0.3f, 0.7f, 1.0f, 1.0f}));
            EX_TRY(
                drawSprite(_game.Ball() - glm::vec2(ballRadius), glm::vec2(ballRadius * 2), {1, 1, 0.8f, 1}, true));

            end();
            sample(_sceneTexture);

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            EX_TRY(start(false));
            use(_screen);

            _screen.params.effect = _settings.effect;
            _screen.params.time = _time;
            bindings.textures[0] = _sceneTexture;
            EX_TRY(vertices(3));
            end();
            return {};
        }

        Status drawGui() override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_R, false))
                    EX_TRY(resetGame());
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
                    _game.Launch();
            }

            if (Sandbox::UI::DrawBreakout(_settings, _game.Lives(), _game.RemainingBricks(),
                                           _game.Won(), _game.GameOver(), _game.WideTime()))
                EX_TRY(resetGame());
            return {};
        }

      private:
        Status createTargets()
        {
            EX_ASSIGN(_sceneTexture,
                      texture({uint32_t(Breakout::canvasWidth), uint32_t(Breakout::canvasHeight)}));
            EX_ASSIGN(_spriteTexture, pixels(Sandbox::Patterns::BreakoutSprite(), VK_FORMAT_R8G8B8A8_UNORM));
            return {};
        }

        Status drawSprite(glm::vec2 position, glm::vec2 size, const glm::vec4& color, bool circle = false)
        {
            _sprite.params.rect = glm::vec4(position, size);
            _sprite.params.tint = color;
            _sprite.params.circle = circle;
            EX_TRY(vertices(6));
            return {};
        }

        Status resetGame()
        {
            const auto path = fs::path(TUTORIAL_ASSETS) / "LearnBreakout" /
                              ("level" + std::to_string(_settings.level + 1) + ".txt");
            std::ifstream input(path);
            if (!input)
                return fail(ErrorKind::Asset, "Failed to open Breakout level");
            if (!_game.Load(input))
                return fail(ErrorKind::Asset, "Invalid Breakout level: expected 5 rows of 10 tiles in range 0..2");
            return {};
        }

        Mesh _array;

        Texture* _sceneTexture{};
        Texture* _spriteTexture{};
        Breakout::Game _game;
        Sandbox::UI::BreakoutSettings _settings;
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
