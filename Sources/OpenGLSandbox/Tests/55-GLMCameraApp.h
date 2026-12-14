#pragma once

#include <glm/gtc/matrix_transform.hpp>
#include "SandboxCommon/Scenes/Lighting.h"

#include "SandboxCommon/Camera/InertialCamera.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"
#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "54-EndlessGridApp.h"
#include "TestUtils.h"

namespace Eugenix
{
    class OGLDevGLMCamera55App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _camera.Reset();
            _gridProgram = MakeShaderProgram(
                EndlessGridTutorial::gridVertexShader,
                EndlessGridTutorial::gridFragmentShader
            );
            _objectProgram = MakeShaderProgram(
                EndlessGridTutorial::objectVertexShader,
                EndlessGridTutorial::objectFragmentShader
            );
            _vertexArray.Create();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.Update(getKeys(), getMouseButtons(), getXChange(), getYChange(), deltaTime);
        }

        void onRender() override
        {
            using namespace Render;

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.075f, 0.09f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const auto projection = glm::perspective(
                glm::radians(_settings.fieldOfView),
                float(width()) / float(height()),
                0.1f,
                300.0f
            );
            const auto viewProjection = projection * _camera.Pose().View();

            _vertexArray.Bind();
            _objectProgram.Bind();
            _objectProgram.SetUniform("viewProjection", viewProjection);
            for (const auto& object : Sandbox::Scenes::GridLandmarks(0.5f))
            {
                _objectProgram.SetUniform("model", object.model);
                _objectProgram.SetUniform("objectColor", object.color);
                Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 36);
            }

            _gridProgram.Bind();
            _gridProgram.SetUniform("viewProjection", viewProjection);
            _gridProgram.SetUniform("cameraPosition", _camera.Pose().Position());
            _gridProgram.SetUniform("gridRadius", 80.0f);
            _gridProgram.SetUniform("cellSize", 0.5f);
            _gridProgram.SetUniform("minPixels", 5.0f);
            _gridProgram.SetUniform("showAxes", true);

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 6);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawInertialCamera(_settings, _camera);
        }

        void onCleanup() override
        {
            _vertexArray.Destroy();
            _gridProgram.Destroy();
            _objectProgram.Destroy();
        }

    private:
        Sandbox::InertialCamera _camera;
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _gridProgram;
        Render::OpenGL::ShaderProgram _objectProgram;
        Sandbox::UI::InertialCameraSettings _settings;
    };
}
