#pragma once
#include "App/SandboxApp.h"
#include "Tests/TestUtils.h"
#include "SandboxCommon/UI/Game.h"

namespace Eugenix
{
    class GameApp final : public SandboxApp
    {
      public:
        GameApp() : SandboxApp(1440, 900) {}

      private:
        Sandbox::Range::Controls controlsState;
        Render::OpenGL::VertexArray vao;
        Render::OpenGL::ShaderProgram shader;
        GLuint uniforms{};
        bool clicked{};

        bool onInit() override
        {
            const auto root = std::filesystem::path(__FILE__).parent_path() / "../../SandboxCommon/Games";
            const auto vert = IO::File::ReadText(root / "Game.vert");
            const auto frag = IO::File::ReadText(root / "Game.frag");
            shader = MakeShaderProgram(vert.data(), frag.data());
            vao.Create();
            glCreateBuffers(1, &uniforms);
            glNamedBufferData(uniforms, sizeof(Sandbox::Range::Frame), nullptr, GL_STREAM_DRAW);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onMouseButtonHandle(int button, int action, int) override
        {
            if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) clicked = true;
        }
        void onUpdate(float dt) override
        {
            int w{},h{};
            double x{},y{};
            glfwGetWindowSize(WindowHandle(), &w, &h);
            glfwGetCursorPos(WindowHandle(), &x, &y);
            controlsState.update(dt, getKeys(), {float(x),float(y)}, {float(w),float(h)},
                                 float(width())/height(), getMouseButtons()[GLFW_MOUSE_BUTTON_RIGHT], clicked);
            clicked = false;
        }
        void onRender() override
        {
            auto& game = controlsState.game;
            game.prepare(float(width())/height());
            glViewport(0,0,width(),height());
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            shader.Bind();
            vao.Bind();
            glNamedBufferSubData(uniforms, 0, sizeof(game.frame), &game.frame);
            glBindBufferBase(GL_UNIFORM_BUFFER, 0, uniforms);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 36, game.count);
        }
        void onDebugUI() override { controlsState.hud(); }
        void onCleanup() override
        {
            if (uniforms) glDeleteBuffers(1,&uniforms);
            vao.Destroy();
            shader.Destroy();
        }
    };
} // namespace Eugenix
