#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include "App/SandboxApp.h"
#include "SandboxCommon/UI/LearnOpenGL/Scene.h"
#include "SandboxCommon/Games/Breakout.h"
#include "SandboxCommon/Games/BreakoutSound.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "TextureUpload.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnBreakout
{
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

}

namespace Eugenix
{
    namespace Breakout = Sandbox::Games::Breakout;

    class LearnOpenGLBreakoutApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace LearnBreakout;
            _sprite = MakeShaderProgram(spriteVertex, spriteFragment);
            _screen = MakeShaderProgram(screenVertex, screenFragment);
            _array.Create();
            if (!createTargets() || !resetGame())
                return false;
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _time += std::min(deltaTime, 0.1f);
            const float direction = float(getKeys()[GLFW_KEY_D] || getKeys()[GLFW_KEY_RIGHT]) -
                                    float(getKeys()[GLFW_KEY_A] || getKeys()[GLFW_KEY_LEFT]);
            _game.Update(deltaTime, direction, _settings.showParticles,
                         _settings.sound ? Breakout::PlayTone : nullptr);
        }

        void onRender() override
        {
            using namespace Breakout;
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
            _spriteTexture.Bind(0);
            glBindSampler(0, 0);
            _array.Bind();
            for (const auto& brick : _game.Bricks())
            {
                if (brick.alive) drawSprite(brick.position, brick.size, glm::vec4(brick.color, 1.0f));
            }
            for (const auto& particle : _game.Particles())
            {
                drawSprite(particle.position, { 7, 7 }, { 1.0f, 0.55f, 0.15f, particle.life / 0.5f }, true);
            }
            for (const auto& powerup : _game.Powerups())
            {
                if (powerup.active) drawSprite(powerup.position, { 26, 14 }, { 0.2f, 1.0f, 0.45f, 1.0f });
            }
            drawSprite({ _game.PaddleX(), paddleY }, { _game.PaddleWidth(), paddleHeight },
                       { 0.3f, 0.7f, 1.0f, 1.0f });
            drawSprite(_game.Ball() - glm::vec2(ballRadius), glm::vec2(ballRadius * 2), { 1, 1, 0.8f, 1 }, true);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _screen.Bind();
            _screen.SetUniform("scene", 0);
            _screen.SetUniform("effect", _settings.effect);
            _screen.SetUniform("time", _time);
            glBindTextureUnit(0, _sceneTexture);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 3);
        }

        void onDebugUI() override
        {
            if (Sandbox::UI::DrawBreakout(_settings, _game.Lives(), _game.RemainingBricks(),
                                           _game.Won(), _game.GameOver(), _game.WideTime()))
                resetGame();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action != GLFW_PRESS)
                return;
            if (key == GLFW_KEY_R)
                resetGame();
            if (key == GLFW_KEY_SPACE)
                _game.Launch();
        }

        void onCleanup() override
        {
            glDeleteFramebuffers(1, &_framebuffer);
            glDeleteTextures(1, &_sceneTexture);
            _spriteTexture.Destroy();
            _array.Destroy();
            _sprite.Destroy();
            _screen.Destroy();
        }

    private:
        bool createTargets()
        {
            glCreateFramebuffers(1, &_framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &_sceneTexture);
            glTextureStorage2D(_sceneTexture, 1, GL_RGBA8, int(Breakout::canvasWidth), int(Breakout::canvasHeight));
            glTextureParameteri(_sceneTexture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_sceneTexture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(_framebuffer, GL_COLOR_ATTACHMENT0, _sceneTexture, 0);
            if (glCheckNamedFramebufferStatus(_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                std::fprintf(stderr, "Failed to create Breakout framebuffer\n");
                return false;
            }
            Tutorial::UploadTexture(_spriteTexture, Sandbox::Patterns::BreakoutSprite(),
                                    {.wrapS = GL_CLAMP_TO_EDGE, .wrapT = GL_CLAMP_TO_EDGE});
            return true;
        }

        void drawSprite(glm::vec2 position, glm::vec2 size, const glm::vec4& color, bool circle = false)
        {
            _sprite.SetUniform("rect", glm::vec4(position, size));
            _sprite.SetUniform("tint", color);
            _sprite.SetUniform("circle", circle);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
        }

        bool resetGame()
        {
            std::error_code error;
            auto directory = std::filesystem::current_path(error);
            const auto filename = "level" + std::to_string(_settings.level + 1) + ".txt";
            while (!error && !directory.empty())
            {
                const auto path = directory / "Sources/OpenGLSandbox/Assets/LearnBreakout" / filename;
                if (std::filesystem::exists(path, error))
                {
                    std::ifstream input(path);
                    if (input && _game.Load(input))
                    {
                        _loadedLevel = _settings.level;
                        return true;
                    }
                    break;
                }
                const auto parent = directory.parent_path();
                if (parent == directory)
                    break;
                directory = parent;
            }
            std::fprintf(stderr, "Cannot load Breakout level %s\n", filename.c_str());
            _settings.level = _loadedLevel;
            return false;
        }

        int _loadedLevel{};
        Render::OpenGL::ShaderProgram _sprite;
        Render::OpenGL::ShaderProgram _screen;
        Render::OpenGL::VertexArray _array;
        GLuint _framebuffer{};
        GLuint _sceneTexture{};
        Render::OpenGL::Texture2D _spriteTexture;
        Breakout::Game _game;
        Sandbox::UI::BreakoutSettings _settings;
        float _time{};
    };
}
