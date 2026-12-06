#pragma once

#include "TutorialSupport/EndlessGridShaders.h"

#include <algorithm>
#include <cmath>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::GLMCameraTutorial
{
    class FirstPersonCamera
    {
    public:
        void Reset()
        {
            _position = glm::vec3(4.0f, 3.0f, 7.0f);
            _velocity = glm::vec3(0.0f);
            _yaw = 30.0f;
            _pitch = -20.0f;
            updateOrientation();
        }

        void Update(bool* keys, bool* buttons, float mouseX, float mouseY, float deltaTime)
        {
            if (buttons[GLFW_MOUSE_BUTTON_RIGHT])
            {
                _yaw -= mouseX * mouseSensitivity;
                _pitch = std::clamp(_pitch + mouseY * mouseSensitivity, -89.0f, 89.0f);
                updateOrientation();
            }

            const float dt = std::clamp(deltaTime, 0.0f, 0.1f);
            glm::vec3 direction(0.0f);
            if (keys[GLFW_KEY_W]) direction += Forward();
            if (keys[GLFW_KEY_S]) direction -= Forward();
            if (keys[GLFW_KEY_D]) direction += Right();
            if (keys[GLFW_KEY_A]) direction -= Right();
            if (keys[GLFW_KEY_E]) direction += Up();
            if (keys[GLFW_KEY_Q]) direction -= Up();

            if (glm::dot(direction, direction) > 0.0f)
            {
                direction = glm::normalize(direction);
                _velocity += direction * acceleration * dt;
            }
            else
            {
                _velocity *= std::exp(-damping * dt);
            }

            const float speedLimit = maxSpeed * (keys[GLFW_KEY_LEFT_SHIFT] ? boost : 1.0f);
            const float speed = glm::length(_velocity);
            if (speed > speedLimit)
            {
                _velocity *= speedLimit / speed;
            }
            _position += _velocity * dt;
        }

        glm::vec3 Position() const { return _position; }
        glm::vec3 Velocity() const { return _velocity; }
        glm::vec3 Forward() const { return _orientation * glm::vec3(0.0f, 0.0f, -1.0f); }
        glm::vec3 Right() const { return _orientation * glm::vec3(1.0f, 0.0f, 0.0f); }
        glm::vec3 Up() const { return _orientation * glm::vec3(0.0f, 1.0f, 0.0f); }
        float Yaw() const { return _yaw; }
        float Pitch() const { return _pitch; }

        glm::mat4 ViewMatrix() const
        {
            return glm::lookAt(_position, _position + Forward(), Up());
        }

        float acceleration{ 18.0f };
        float damping{ 5.0f };
        float maxSpeed{ 4.0f };
        float boost{ 3.0f };
        float mouseSensitivity{ 0.12f };

    private:
        void updateOrientation()
        {
            // Right-handed camera: local forward is -Z, with yaw around world Y.
            const auto yaw = glm::angleAxis(glm::radians(_yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto pitch = glm::angleAxis(glm::radians(_pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            _orientation = glm::normalize(yaw * pitch);
        }

        glm::vec3 _position{ 4.0f, 3.0f, 7.0f };
        glm::vec3 _velocity{ 0.0f };
        glm::quat _orientation{ 1.0f, 0.0f, 0.0f, 0.0f };
        float _yaw{ 30.0f };
        float _pitch{ -20.0f };
    };
}

namespace Eugenix
{
    class OGLDevGLMCamera55App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _camera.Reset();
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
                glm::radians(_fieldOfView),
                float(width()) / float(height()),
                0.1f,
                300.0f
            );
            const auto viewProjection = projection * _camera.ViewMatrix();

            _vertexArray.Bind();
            _objectProgram.Bind();
            _objectProgram.SetUniform("viewProjection", viewProjection);
            drawObject(glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.90f, 0.50f, 0.22f));
            drawObject(glm::vec3(2.0f, 0.5f, -2.0f), glm::vec3(0.25f, 0.65f, 0.85f));
            drawObject(glm::vec3(-2.0f, 0.5f, -3.0f), glm::vec3(0.48f, 0.75f, 0.34f));

            _gridProgram.Bind();
            _gridProgram.SetUniform("viewProjection", viewProjection);
            _gridProgram.SetUniform("cameraPosition", _camera.Position());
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
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 335.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 55: GLM Camera");

            const auto position = _camera.Position();
            const auto forward = _camera.Forward();
            const auto right = _camera.Right();
            const auto up = _camera.Up();
            ImGui::Text("Position: %.2f  %.2f  %.2f", position.x, position.y, position.z);
            ImGui::Text("Forward:  %.2f  %.2f  %.2f", forward.x, forward.y, forward.z);
            ImGui::Text("Right:    %.2f  %.2f  %.2f", right.x, right.y, right.z);
            ImGui::Text("Up:       %.2f  %.2f  %.2f", up.x, up.y, up.z);
            ImGui::Text("Yaw: %.1f  Pitch: %.1f  Speed: %.2f", _camera.Yaw(), _camera.Pitch(), glm::length(_camera.Velocity()));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Acceleration", &_camera.acceleration, 1.0f, 50.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Damping", &_camera.damping, 1.0f, 12.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Max speed", &_camera.maxSpeed, 1.0f, 12.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Field of view", &_fieldOfView, 30.0f, 90.0f);
            if (ImGui::Button("Reset camera"))
            {
                _camera.Reset();
            }
            ImGui::TextUnformatted("WASD / Q,E: move; Shift: boost; RMB: look.");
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
            _objectProgram.SetUniform("model", glm::translate(glm::mat4(1.0f), position));
            _objectProgram.SetUniform("objectColor", color);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 36);
        }

        GLMCameraTutorial::FirstPersonCamera _camera;
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _gridProgram;
        Render::OpenGL::ShaderProgram _objectProgram;
        float _fieldOfView{ 45.0f };
    };
}
