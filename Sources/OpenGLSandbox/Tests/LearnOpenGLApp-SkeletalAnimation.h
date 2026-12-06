#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnSkeletal
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        float weight;
    };

    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in float childWeight;
uniform mat4 viewProjection;
uniform mat4 bones[2];
uniform int bindPose;
out vec3 worldNormal;
out float weight;
void main()
{
    mat4 skin = bindPose != 0 ? mat4(1.0) : bones[0] * (1.0 - childWeight) + bones[1] * childWeight;
    vec4 world = skin * vec4(position, 1.0);
    worldNormal = normalize(mat3(skin) * normal);
    weight = childWeight;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 worldNormal;
in float weight;
uniform int viewWeights;
out vec4 color;
void main()
{
    vec3 base = viewWeights != 0 ? mix(vec3(0.1, 0.4, 1.0), vec3(1.0, 0.3, 0.05), weight)
                                 : vec3(0.7, 0.55, 0.3);
    float diffuse = max(dot(normalize(worldNormal), normalize(vec3(0.3, 0.7, 1.0))), 0.0);
    color = vec4(base * (0.25 + 0.75 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLSkeletalAnimationApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnSkeletal::vertex, LearnSkeletal::fragment);
            createMesh();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time = std::fmod(_time + std::min(deltaTime, 0.1f) * _speed, 4.0f);
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0) return;
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f
            ) * _camera.CalculateViewMatrix();
            const float blend = _time < 2.0f ? _time / 2.0f : (4.0f - _time) / 2.0f;
            const auto first = glm::angleAxis(glm::radians(-55.0f), glm::vec3(0, 0, 1));
            const auto second = glm::angleAxis(glm::radians(55.0f), glm::vec3(0, 0, 1));
            const auto joint = glm::mat4_cast(glm::slerp(first, second, blend));
            const auto root = glm::rotate(glm::mat4(1.0f), glm::radians(8.0f) * std::sin(_time * 1.570796f), glm::vec3(0, 0, 1));
            const auto child = root * glm::translate(glm::mat4(1.0f), glm::vec3(2, 0, 0)) * joint *
                glm::translate(glm::mat4(1.0f), glm::vec3(-2, 0, 0));

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("bones[0]", root);
            _program.SetUniform("bones[1]", child);
            _program.SetUniform("bindPose", _bindPose);
            _program.SetUniform("viewWeights", _viewWeights);
            _array.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(425, 190), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Skeletal Animation");
            ImGui::Checkbox("Animate", &_animate);
            ImGui::Checkbox("Bind pose", &_bindPose);
            ImGui::Checkbox("Show bone weights", &_viewWeights);
            ImGui::SliderFloat("Animation speed", &_speed, 0.0f, 2.0f);
            ImGui::SliderFloat("Clip time", &_time, 0.0f, 3.999f);
            ImGui::TextUnformatted("Blue: root bone; orange: child bone.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _array.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _program.Destroy();
        }

    private:
        void createMesh()
        {
            using LearnSkeletal::Vertex;
            constexpr int segments = 48;
            constexpr int sides = 24;
            constexpr float pi = 3.14159265359f;
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int x = 0; x <= segments; ++x)
            {
                const float position = 4.0f * float(x) / segments;
                const float t = std::clamp((position - 1.4f) / 1.2f, 0.0f, 1.0f);
                const float weight = t * t * (3.0f - 2.0f * t);
                for (int side = 0; side <= sides; ++side)
                {
                    const float angle = 2.0f * pi * float(side) / sides;
                    const glm::vec3 normal(0, std::cos(angle), std::sin(angle));
                    vertices.push_back({ glm::vec3(position, 0, 0) + normal * 0.45f, normal, weight });
                }
            }
            for (int x = 0; x < segments; ++x)
            {
                for (int side = 0; side < sides; ++side)
                {
                    const uint32_t a = uint32_t(x * (sides + 1) + side);
                    const uint32_t b = a + sides + 1;
                    indices.insert(indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
                }
            }
            _indexCount = uint32_t(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(Vertex));
            _array.AttachIndices(_indices);
            _array.Attribute({ 0, 3, Render::DataType::Float, false, offsetof(Vertex, position) });
            _array.Attribute({ 1, 3, Render::DataType::Float, false, offsetof(Vertex, normal) });
            _array.Attribute({ 2, 1, Render::DataType::Float, false, offsetof(Vertex, weight) });
        }

        Camera _camera { glm::vec3(2, 0, 8), glm::vec3(0, 1, 0), -90.0f, 0.0f, 4.0f, 0.12f };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        uint32_t _indexCount{};
        float _time{};
        float _speed{ 1.0f };
        bool _animate{ true };
        bool _bindPose{};
        bool _viewWeights{ true };
    };
}
