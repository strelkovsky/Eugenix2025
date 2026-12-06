#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/glm.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall PlaySoundA(const char*, void*, unsigned int);
#pragma comment(lib, "winmm.lib")
#endif

namespace Eugenix::LearnBreakout
{
    constexpr float canvasWidth = 800.0f;
    constexpr float canvasHeight = 600.0f;

    inline void playTone(bool high)
    {
#if defined(_WIN32)
        // The asynchronous player keeps the memory pointer, so both WAVs have static lifetime.
        static const auto waves = []
        {
            constexpr int samples = 2400;
            std::array<std::array<uint8_t, 44 + samples>, 2> result{};
            for (int sound = 0; sound < 2; ++sound)
            {
                auto& wav = result[sound];
                const auto put32 = [&](int offset, uint32_t value)
                {
                    for (int i = 0; i < 4; ++i) wav[offset + i] = uint8_t(value >> (i * 8));
                };
                const auto put16 = [&](int offset, uint16_t value)
                {
                    wav[offset] = uint8_t(value);
                    wav[offset + 1] = uint8_t(value >> 8);
                };
                wav[0] = 'R';
                wav[1] = 'I';
                wav[2] = 'F';
                wav[3] = 'F';
                put32(4, 36 + samples);
                wav[8] = 'W';
                wav[9] = 'A';
                wav[10] = 'V';
                wav[11] = 'E';
                wav[12] = 'f';
                wav[13] = 'm';
                wav[14] = 't';
                wav[15] = ' ';
                put32(16, 16);
                put16(20, 1);
                put16(22, 1);
                put32(24, 24000);
                put32(28, 24000);
                put16(32, 1);
                put16(34, 8);
                wav[36] = 'd';
                wav[37] = 'a';
                wav[38] = 't';
                wav[39] = 'a';
                put32(40, samples);
                for (int i = 0; i < samples; ++i)
                {
                    const float t = float(i) / 24000.0f;
                    const float envelope = 1.0f - float(i) / samples;
                    const float frequency = sound ? 660.0f : 400.0f;
                    wav[44 + i] = uint8_t(128.0f + 32.0f * envelope * std::sin(6.2831853f * frequency * t));
                }
            }
            return result;
        }();
        constexpr unsigned int flags = 0x0001 | 0x0002 | 0x0004; // async, no default sound, memory
        PlaySoundA(reinterpret_cast<const char*>(waves[high ? 1 : 0].data()), nullptr, flags);
#else
        (void)high;
#endif
    }

    inline constexpr std::string_view spriteVertex = R"glsl(
#version 460 core
uniform vec4 rect;
out vec2 uv;
void main()
{
    const vec2 points[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(1,1), vec2(0,0), vec2(1,1), vec2(0,1));
    uv = points[gl_VertexID];
    vec2 p = rect.xy + uv * rect.zw;
    gl_Position = vec4(p / vec2(800.0, 600.0) * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view spriteFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D spriteTexture;
uniform vec4 tint;
uniform int circle;
out vec4 color;
void main()
{
    if (circle != 0 && length(uv - 0.5) > 0.5) discard;
    color = tint * texture(spriteTexture, uv);
}
)glsl";

    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view screenFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D scene;
uniform int effect;
uniform float time;
out vec4 color;
void main()
{
    vec2 coord = uv;
    if (effect == 1) coord.x += sin(coord.y * 40.0 + time * 25.0) * 0.005;
    vec3 result = texture(scene, coord).rgb;
    if (effect == 2) result = vec3(1.0) - result;
    color = vec4(result, 1.0);
}
)glsl";

    struct Brick
    {
        glm::vec2 position;
        glm::vec2 size;
        glm::vec3 color;
        bool alive{ true };
        bool solid{};
    };

    struct Particle
    {
        glm::vec2 position;
        glm::vec2 velocity;
        float life{};
    };

    struct Powerup
    {
        glm::vec2 position;
        bool active{};
    };
}

namespace Eugenix
{
    class LearnOpenGLBreakoutApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace LearnBreakout;
            _sprite = MakeShaderProgram(spriteVertex, spriteFragment);
            _screen = MakeShaderProgram(screenVertex, screenFragment);
            _array.Create();
            createTargets();
            resetGame();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _time += std::min(deltaTime, 0.1f);
            _accumulator += std::min(deltaTime, 0.05f);
            while (_accumulator >= fixedStep)
            {
                updateGame(fixedStep);
                _accumulator -= fixedStep;
            }
        }

        void onRender() override
        {
            using namespace LearnBreakout;
            if (width() <= 0 || height() <= 0) return;
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
            Render::OpenGL::Commands::Viewport(0, 0, int(canvasWidth), int(canvasHeight));
            glClearColor(0.025f, 0.04f, 0.08f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            _sprite.Bind();
            _sprite.SetUniform("spriteTexture", 0);
            glBindTextureUnit(0, _spriteTexture);
            glBindSampler(0, 0);
            _array.Bind();
            for (const auto& brick : _bricks)
            {
                if (brick.alive) drawSprite(brick.position, brick.size, glm::vec4(brick.color, 1.0f));
            }
            for (const auto& particle : _particles)
            {
                drawSprite(particle.position, { 7, 7 }, { 1.0f, 0.55f, 0.15f, particle.life / 0.5f }, true);
            }
            for (const auto& powerup : _powerups)
            {
                if (powerup.active) drawSprite(powerup.position, { 26, 14 }, { 0.2f, 1.0f, 0.45f, 1.0f });
            }
            drawSprite({ _paddleX, paddleY }, { paddleWidth(), paddleHeight }, { 0.3f, 0.7f, 1.0f, 1.0f });
            drawSprite(_ball - glm::vec2(ballRadius), glm::vec2(ballRadius * 2), { 1, 1, 0.8f, 1 }, true);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _screen.Bind();
            _screen.SetUniform("scene", 0);
            _screen.SetUniform("effect", _effect);
            _screen.SetUniform("time", _time);
            glBindTextureUnit(0, _sceneTexture);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 3);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(480, 230), ImGuiCond_Appearing);
            ImGui::SetNextWindowBgAlpha(0.85f);
            ImGui::Begin("LearnOpenGL: Breakout");
            ImGui::Text("Lives: %d | Bricks: %d", _lives, remainingBricks());
            const char* status = _won ? "Victory! Press R to restart." :
                (_gameOver ? "Game over. Press R to restart." : "A/D or arrows: move; Space: launch; R: restart");
            ImGui::TextUnformatted(status);
            const char* levels[] = { "Level 1", "Level 2", "Level 3" };
            if (ImGui::Combo("Level", &_level, levels, IM_ARRAYSIZE(levels))) resetGame();
            const char* effects[] = { "None", "Wave", "Invert" };
            ImGui::Combo("Postprocess", &_effect, effects, IM_ARRAYSIZE(effects));
            ImGui::Checkbox("Particles", &_showParticles);
#if defined(_WIN32)
            ImGui::Checkbox("Sound effects", &_sound);
#endif
            ImGui::Text("Wide paddle: %.1f s", _wideTime);
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action != GLFW_PRESS) return;
            if (key == GLFW_KEY_R) resetGame();
            if (key == GLFW_KEY_SPACE && !_gameOver && !_won) _stuck = false;
        }

        void onCleanup() override
        {
            glDeleteFramebuffers(1, &_framebuffer);
            glDeleteTextures(1, &_sceneTexture);
            glDeleteTextures(1, &_spriteTexture);
            _array.Destroy();
            _sprite.Destroy();
            _screen.Destroy();
        }

    private:
        void createTargets()
        {
            glCreateFramebuffers(1, &_framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &_sceneTexture);
            glTextureStorage2D(_sceneTexture, 1, GL_RGBA8, 800, 600);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(_framebuffer, GL_COLOR_ATTACHMENT0, _sceneTexture, 0);
            if (glCheckNamedFramebufferStatus(_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                throw std::runtime_error("Failed to create Breakout framebuffer");
            }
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
            glCreateTextures(GL_TEXTURE_2D, 1, &_spriteTexture);
            glTextureStorage2D(_spriteTexture, 1, GL_RGBA8, size, size);
            glTextureSubImage2D(_spriteTexture, 0, 0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            glTextureParameteri(_spriteTexture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_spriteTexture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_spriteTexture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_spriteTexture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        void drawSprite(glm::vec2 position, glm::vec2 size, const glm::vec4& color, bool circle = false)
        {
            _sprite.SetUniform("rect", glm::vec4(position, size));
            _sprite.SetUniform("tint", color);
            _sprite.SetUniform("circle", circle);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
        }

        void resetBall()
        {
            _ball = { _paddleX + paddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius };
            _velocity = { 135.0f, 250.0f };
            _stuck = true;
        }

        void resetGame()
        {
            using namespace LearnBreakout;
            _bricks.clear();
            _particles.clear();
            _powerups.clear();
            _paddleX = 340.0f;
            _lives = 3;
            _wideTime = 0.0f;
            _gameOver = false;
            _won = false;
            _destroyed = 0;
            const auto path = findLevel(_level);
            std::ifstream input(path);
            if (!input) throw std::runtime_error("Failed to open Breakout level");
            for (int row = 0; row < 5; ++row)
            {
                for (int column = 0; column < 10; ++column)
                {
                    int tile = -1;
                    if (!(input >> tile) || tile < 0 || tile > 2)
                    {
                        throw std::runtime_error("Invalid Breakout level: expected 5 rows of 10 tiles in range 0..2");
                    }
                    if (tile == 0) continue;
                    const bool solid = tile == 1;
                    const glm::vec3 color = solid ? glm::vec3(0.6f) : glm::vec3(0.28f + row * 0.13f, 0.3f + column * 0.05f, 0.65f);
                    _bricks.push_back({ { 35.0f + column * 73.0f, 514.0f - row * 31.0f }, { 68.0f, 25.0f }, color, true, solid });
                }
            }
            resetBall();
        }

        static std::filesystem::path findLevel(int level)
        {
            auto directory = std::filesystem::current_path();
            const auto filename = "level" + std::to_string(level + 1) + ".txt";
            while (!directory.empty())
            {
                const auto path = directory / "Sources/OpenGLSandbox/Assets/LearnBreakout" / filename;
                if (std::filesystem::exists(path)) return path;
                const auto parent = directory.parent_path();
                if (parent == directory) break;
                directory = parent;
            }
            throw std::runtime_error("Cannot find Breakout levels in project tree");
        }

        float paddleWidth() const { return _wideTime > 0.0f ? 180.0f : 120.0f; }

        int remainingBricks() const
        {
            return int(std::count_if(_bricks.begin(), _bricks.end(), [](const auto& brick) { return brick.alive && !brick.solid; }));
        }

        void updateGame(float dt)
        {
            using namespace LearnBreakout;
            if (_gameOver || _won) return;
            _wideTime = std::max(0.0f, _wideTime - dt);
            const float direction = float(getKeys()[GLFW_KEY_D] || getKeys()[GLFW_KEY_RIGHT]) -
                float(getKeys()[GLFW_KEY_A] || getKeys()[GLFW_KEY_LEFT]);
            _paddleX = std::clamp(_paddleX + direction * 420.0f * dt, 0.0f, canvasWidth - paddleWidth());
            if (_stuck)
            {
                _ball = { _paddleX + paddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius };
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
                    if (--_lives == 0) _gameOver = true;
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
                        _particles.push_back({ _ball, -_velocity * 0.08f, 0.5f });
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
                if (!powerup.active) continue;
                powerup.position.y -= 90.0f * dt;
                if (powerup.position.y < -20.0f) powerup.active = false;
                if (powerup.position.x + 26.0f >= _paddleX && powerup.position.x <= _paddleX + paddleWidth() &&
                    powerup.position.y <= paddleY + paddleHeight && powerup.position.y + 14.0f >= paddleY)
                {
                    _wideTime = 10.0f;
                    powerup.active = false;
                    if (_sound) playTone(true);
                }
            }
            _won = remainingBricks() == 0;
        }

        void collidePaddle()
        {
            if (_stuck || _velocity.y >= 0.0f) return;
            const float top = paddleY + paddleHeight;
            if (_ball.y - ballRadius <= top && _ball.y >= paddleY &&
                _ball.x >= _paddleX - ballRadius && _ball.x <= _paddleX + paddleWidth() + ballRadius)
            {
                const float relative = std::clamp(
                    (_ball.x - (_paddleX + paddleWidth() * 0.5f)) / (paddleWidth() * 0.5f), -1.0f, 1.0f
                );
                const float speed = glm::length(_velocity);
                _velocity = glm::normalize(glm::vec2(relative * 1.4f, 1.0f)) * speed;
                _ball.y = top + ballRadius;
                if (_sound) LearnBreakout::playTone(false);
            }
        }

        void collideBricks()
        {
            for (auto& brick : _bricks)
            {
                if (!brick.alive) continue;
                const glm::vec2 closest = glm::clamp(_ball, brick.position, brick.position + brick.size);
                const glm::vec2 delta = _ball - closest;
                const float distanceSquared = glm::dot(delta, delta);
                if (distanceSquared >= ballRadius * ballRadius) continue;
                if (!brick.solid)
                {
                    brick.alive = false;
                    if (++_destroyed % 6 == 0) _powerups.push_back({ brick.position, true });
                }
                if (_sound) LearnBreakout::playTone(!brick.solid);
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
        Render::OpenGL::ShaderProgram _sprite;
        Render::OpenGL::ShaderProgram _screen;
        Render::OpenGL::VertexArray _array;
        GLuint _framebuffer{};
        GLuint _sceneTexture{};
        GLuint _spriteTexture{};
        std::vector<LearnBreakout::Brick> _bricks;
        std::vector<LearnBreakout::Particle> _particles;
        std::vector<LearnBreakout::Powerup> _powerups;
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
        bool _showParticles{ true };
        bool _sound{};
    };
}
