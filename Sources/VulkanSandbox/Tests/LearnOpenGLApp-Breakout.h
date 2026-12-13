#pragma once
#include "Tutorials/RasterLesson.h"
#include "Tutorials/Simulation.h"
namespace Eugenix::Vulkan::Tutorial
{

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
        Result<> prepareSample() override
        {

            using namespace BrickGame;

            EX_TRY(createTargets());
            EX_TRY(resetGame());
            return {};
        }

        void update(float deltaTime) override
        {
            _time += std::min(deltaTime, 0.1f);
            _accumulator += std::min(deltaTime, 0.05f);
            while (_accumulator >= fixedStep)
            {
                updateGame(fixedStep);
                _accumulator -= fixedStep;
            }
        }

        Result<> drawSample() override
        {

            using namespace BrickGame;
            if (width() <= 0 || height() <= 0)
                return {};

            clearColor(0.025f, 0.04f, 0.08f, 1.0f);
            begin({_sceneTexture});
            use(_sprite);

            bindings.textures[0] = _spriteTexture;

            select(_array);
            for (const auto& brick : _bricks)
            {
                if (brick.alive)
                    EX_TRY(drawSprite(brick.position, brick.size, glm::vec4(brick.color, 1.0f)));
            }
            for (const auto& particle : _particles)
            {
                EX_TRY(
                    drawSprite(particle.position, {7, 7}, {1.0f, 0.55f, 0.15f, particle.life / 0.5f}, true));
            }
            for (const auto& powerup : _powerups)
            {
                if (powerup.active)
                    EX_TRY(drawSprite(powerup.position, {26, 14}, {0.2f, 1.0f, 0.45f, 1.0f}));
            }
            EX_TRY(drawSprite({_paddleX, paddleY}, {paddleWidth(), paddleHeight}, {0.3f, 0.7f, 1.0f, 1.0f}));
            EX_TRY(
                drawSprite(_ball - glm::vec2(ballRadius), glm::vec2(ballRadius * 2), {1, 1, 0.8f, 1}, true));

            end();
            sample(_sceneTexture);

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            start(false);
            use(_screen);

            _screen.params.effect = _effect;
            _screen.params.time = _time;
            bindings.textures[0] = _sceneTexture;
            EX_TRY(vertices(3));
            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_R, false))
                    EX_TRY(resetGame());
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !_gameOver && !_won)
                    _stuck = false;
            }
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(480, 230), ImGuiCond_Appearing);
            ImGui::SetNextWindowBgAlpha(0.85f);
            ImGui::Begin("LearnOpenGL: Breakout");
            ImGui::Text("Lives: %d | Bricks: %d", _lives, remainingBricks());
            const char* status = _won ? "Victory! Press R to restart."
                                      : (_gameOver ? "Game over. Press R to restart."
                                                   : "A/D or arrows: move; Space: launch; R: restart");
            ImGui::TextUnformatted(status);
            const char* levels[] = {"Level 1", "Level 2", "Level 3"};
            if (ImGui::Combo("Level", &_level, levels, IM_ARRAYSIZE(levels)))
                EX_TRY(resetGame());
            const char* effects[] = {"None", "Wave", "Invert"};
            ImGui::Combo("Postprocess", &_effect, effects, IM_ARRAYSIZE(effects));
            ImGui::Checkbox("Particles", &_showParticles);
#if defined(_WIN32)
            ImGui::Checkbox("Sound effects", &_sound);
#endif
            ImGui::Text("Wide paddle: %.1f s", _wideTime);
            ImGui::End();
            return {};
        }

      private:
        Result<> createTargets()
        {
            EX_ASSIGN(_sceneTexture,
                      texture({uint32_t(BrickGame::canvasWidth), uint32_t(BrickGame::canvasHeight)}));
            constexpr int size = 8;
            std::array<uint8_t, size * size * 4> pixels{};
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const uint8_t value = (x == 0 || y == 0 || x == size - 1 || y == size - 1) ? 190 : 255;
                    const int index = (y * size + x) * 4;
                    pixels[index] = pixels[index + 1] = pixels[index + 2] = value;
                    pixels[index + 3] = 255;
                }
            }
            EX_ASSIGN(_spriteTexture,
                      this->pixels(size, size, VK_FORMAT_R8G8B8A8_UNORM, pixels.data(), pixels.size()));
            return {};
        }

        Result<> drawSprite(glm::vec2 position, glm::vec2 size, const glm::vec4& color, bool circle = false)
        {
            _sprite.params.rect = glm::vec4(position, size);
            _sprite.params.tint = color;
            _sprite.params.circle = circle;
            EX_TRY(vertices(6));
            return {};
        }

        void resetBall()
        {
            _ball = {_paddleX + paddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius};
            _velocity = {135.0f, 250.0f};
            _stuck = true;
        }

        Result<> resetGame()
        {
            using namespace BrickGame;
            _bricks.clear();
            _particles.clear();
            _powerups.clear();
            _paddleX = 340.0f;
            _lives = 3;
            _wideTime = 0.0f;
            _gameOver = false;
            _won = false;
            _destroyed = 0;
            const auto path =
                fs::path(TUTORIAL_ASSETS) / "LearnBreakout" / ("level" + std::to_string(_level + 1) + ".txt");
            std::ifstream input(path);
            if (!input)
                return fail(ErrorKind::Asset, "Failed to open Breakout level");
            for (int row = 0; row < 5; ++row)
            {
                for (int column = 0; column < 10; ++column)
                {
                    int tile = -1;
                    if (!(input >> tile) || tile < 0 || tile > 2)
                    {
                        return fail(ErrorKind::Asset,
                                    "Invalid Breakout level: expected 5 rows of 10 tiles in range 0..2");
                    }
                    if (tile == 0)
                        continue;
                    const bool solid = tile == 1;
                    const glm::vec3 color =
                        solid ? glm::vec3(0.6f)
                              : glm::vec3(0.28f + row * 0.13f, 0.3f + column * 0.05f, 0.65f);
                    _bricks.push_back(
                        {{35.0f + column * 73.0f, 514.0f - row * 31.0f}, {68.0f, 25.0f}, color, true, solid});
                }
            }
            resetBall();
            return {};
        }

        float paddleWidth() const
        {
            return _wideTime > 0.0f ? 180.0f : 120.0f;
        }

        int remainingBricks() const
        {
            return int(std::count_if(_bricks.begin(), _bricks.end(),
                                     [](const auto& brick) { return brick.alive && !brick.solid; }));
        }

        void updateGame(float dt)
        {
            using namespace BrickGame;
            if (_gameOver || _won)
                return;
            _wideTime = std::max(0.0f, _wideTime - dt);
            const float direction = float(getKeys()[GLFW_KEY_D] || getKeys()[GLFW_KEY_RIGHT]) -
                                    float(getKeys()[GLFW_KEY_A] || getKeys()[GLFW_KEY_LEFT]);
            _paddleX = std::clamp(_paddleX + direction * 420.0f * dt, 0.0f, canvasWidth - paddleWidth());
            if (_stuck)
            {
                _ball = {_paddleX + paddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius};
            }
            else
            {
                _ball += _velocity * dt;
                if (_ball.x < ballRadius)
                {
                    _ball.x = ballRadius;
                    _velocity.x = std::abs(_velocity.x);
                }
                if (_ball.x > canvasWidth - ballRadius)
                {
                    _ball.x = canvasWidth - ballRadius;
                    _velocity.x = -std::abs(_velocity.x);
                }
                if (_ball.y > canvasHeight - ballRadius)
                {
                    _ball.y = canvasHeight - ballRadius;
                    _velocity.y = -std::abs(_velocity.y);
                }
                if (_ball.y < -ballRadius)
                {
                    if (--_lives == 0)
                        _gameOver = true;
                    resetBall();
                }
                collidePaddle();
                collideBricks();
                if (_showParticles)
                {
                    _particleClock += dt;
                    if (_particleClock >= 0.025f)
                    {
                        _particleClock = 0.0f;
                        _particles.push_back({_ball, -_velocity * 0.08f, 0.5f});
                    }
                }
            }
            for (auto& particle : _particles)
            {
                particle.position += particle.velocity * dt;
                particle.life -= dt;
            }
            std::erase_if(_particles, [](const auto& particle) { return particle.life <= 0.0f; });
            for (auto& powerup : _powerups)
            {
                if (!powerup.active)
                    continue;
                powerup.position.y -= 90.0f * dt;
                if (powerup.position.y < -20.0f)
                    powerup.active = false;
                if (powerup.position.x + 26.0f >= _paddleX &&
                    powerup.position.x <= _paddleX + paddleWidth() &&
                    powerup.position.y <= paddleY + paddleHeight && powerup.position.y + 14.0f >= paddleY)
                {
                    _wideTime = 10.0f;
                    powerup.active = false;
                    if (_sound)
                        playTone(true);
                }
            }
            _won = remainingBricks() == 0;
        }

        void collidePaddle()
        {
            if (_stuck || _velocity.y >= 0.0f)
                return;
            const float top = paddleY + paddleHeight;
            if (_ball.y - ballRadius <= top && _ball.y >= paddleY && _ball.x >= _paddleX - ballRadius &&
                _ball.x <= _paddleX + paddleWidth() + ballRadius)
            {
                const float relative = std::clamp(
                    (_ball.x - (_paddleX + paddleWidth() * 0.5f)) / (paddleWidth() * 0.5f), -1.0f, 1.0f);
                const float speed = glm::length(_velocity);
                _velocity = glm::normalize(glm::vec2(relative * 1.4f, 1.0f)) * speed;
                _ball.y = top + ballRadius;
                if (_sound)
                    BrickGame::playTone(false);
            }
        }

        void collideBricks()
        {
            for (auto& brick : _bricks)
            {
                if (!brick.alive)
                    continue;
                const glm::vec2 closest = glm::clamp(_ball, brick.position, brick.position + brick.size);
                const glm::vec2 delta = _ball - closest;
                const float distanceSquared = glm::dot(delta, delta);
                if (distanceSquared >= ballRadius * ballRadius)
                    continue;
                if (!brick.solid)
                {
                    brick.alive = false;
                    if (++_destroyed % 6 == 0)
                        _powerups.push_back({brick.position, true});
                }
                if (_sound)
                    BrickGame::playTone(!brick.solid);
                if (std::abs(delta.x) > std::abs(delta.y))
                {
                    _velocity.x = delta.x < 0.0f ? -std::abs(_velocity.x) : std::abs(_velocity.x);
                    _ball.x = closest.x + (delta.x < 0.0f ? -ballRadius : ballRadius);
                }
                else
                {
                    _velocity.y = delta.y < 0.0f ? -std::abs(_velocity.y) : std::abs(_velocity.y);
                    _ball.y = closest.y + (delta.y < 0.0f ? -ballRadius : ballRadius);
                }
                break;
            }
        }

        static constexpr float fixedStep = 1.0f / 120.0f;
        static constexpr float paddleY = 35.0f;
        static constexpr float paddleHeight = 18.0f;
        static constexpr float ballRadius = 10.0f;

        Mesh _array;

        Texture* _sceneTexture{};
        Texture* _spriteTexture{};
        std::vector<BrickGame::Brick> _bricks;
        std::vector<BrickGame::Particle> _particles;
        std::vector<BrickGame::Powerup> _powerups;
        glm::vec2 _ball{};
        glm::vec2 _velocity{};
        float _paddleX{};
        float _accumulator{};
        float _time{};
        float _particleClock{};
        float _wideTime{};
        int _lives{};
        int _destroyed{};
        int _effect{};
        int _level{};
        bool _stuck{};
        bool _gameOver{};
        bool _won{};
        bool _showParticles{true};
        bool _sound{};
    };
} // namespace Eugenix::Vulkan::Tutorial
