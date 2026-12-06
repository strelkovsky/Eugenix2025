#pragma once

#include "TutorialSupport/EndlessGridShaders.h"

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix
{
    class OGLDevEndlessGrid54App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _gridProgram = MakeShaderProgram(
                Tutorial::EndlessGridShaders::gridVertexShader,
                Tutorial::EndlessGridShaders::gridFragmentShader
            );
            _objectProgram = MakeShaderProgram(
                Tutorial::EndlessGridShaders::objectVertexShader,
                Tutorial::EndlessGridShaders::objectFragmentShader
            );
            _vertexArray.Create();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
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

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                300.0f
            ) * _camera.CalculateViewMatrix();

            _vertexArray.Bind();
            _objectProgram.Bind();
            _objectProgram.SetUniform("viewProjection", viewProjection);
            drawObject(glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.90f, 0.50f, 0.22f));
            drawObject(glm::vec3(2.0f, 0.0f, -2.0f), glm::vec3(0.25f, 0.65f, 0.85f));
            drawObject(glm::vec3(-2.0f, 0.5f, -3.0f), glm::vec3(0.48f, 0.75f, 0.34f));

            _gridProgram.Bind();
            _gridProgram.SetUniform("viewProjection", viewProjection);
            _gridProgram.SetUniform("cameraPosition", _camera.getCameraPosition());
            _gridProgram.SetUniform("gridRadius", _gridRadius);
            _gridProgram.SetUniform("cellSize", _cellSize);
            _gridProgram.SetUniform("minPixels", _minPixels);
            _gridProgram.SetUniform("showAxes", _showAxes);

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 6);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(370.0f, 175.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 54: Endless Grid");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Cell size", &_cellSize, 0.05f, 2.0f, "%.2f");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Grid radius", &_gridRadius, 20.0f, 150.0f, "%.0f");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Minimum pixels", &_minPixels, 2.0f, 20.0f, "%.1f");
            ImGui::Checkbox("Show world axes", &_showAxes);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _vertexArray.Destroy();
            _gridProgram.Destroy();
            _objectProgram.Destroy();
        }

    private:
        void drawObject(const glm::vec3& position, const glm::vec3& color)
        {
            const auto model = glm::translate(glm::mat4(1.0f), position);
            _objectProgram.SetUniform("model", model);
            _objectProgram.SetUniform("objectColor", color);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 36);
        }

        Camera _camera
        {
            glm::vec3(5.0f, 4.0f, 8.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -122.0f,
            -22.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _gridProgram;
        Render::OpenGL::ShaderProgram _objectProgram;
        float _cellSize{ 0.25f };
        float _gridRadius{ 80.0f };
        float _minPixels{ 5.0f };
        bool _showAxes{ true };
    };
}
