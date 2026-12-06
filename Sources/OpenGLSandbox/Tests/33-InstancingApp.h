#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::InstancingTutorial
{
    struct Vertex { glm::vec3 position; glm::vec3 normal; };

    // A mat4 occupies four consecutive attribute locations. Binding 1 has a
    // divisor of one, so all vertices of an instance use the same matrix.
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in mat4 instanceWorld;
uniform mat4 viewProjection;
uniform mat4 singleWorld;
uniform int instanced;
uniform int singleIndex;
out vec3 worldPosition;
out vec3 worldNormal;
flat out int instanceIndex;
void main() {
    mat4 world = instanced != 0 ? instanceWorld : singleWorld;
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = normalize(mat3(world) * normal);
    instanceIndex = instanced != 0 ? gl_InstanceID : singleIndex;
    gl_Position = viewProjection * p;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
flat in int instanceIndex;
out vec4 color;
void main() {
    const vec3 palette[4] = vec3[4](vec3(0.30, 0.62, 0.88), vec3(0.90, 0.52, 0.24),
                                      vec3(0.40, 0.75, 0.42), vec3(0.75, 0.46, 0.76));
    vec3 light = normalize(vec3(2.0, 12.0, 8.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    color = vec4(palette[instanceIndex % 4] * (0.25 + 0.75 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevInstancingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(InstancingTutorial::vertexShader, InstancingTutorial::fragmentShader);
            createGeometry();
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
            glClearColor(0.08f, 0.11f, 0.16f, 1.0f);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate) _time += deltaTime;
            const int count = _gridSide * _gridSide;
            _matrices.resize(count);
            for (int i = 0; i < count; ++i)
            {
                const int x = i % _gridSide, z = i / _gridSide;
                const float center = float(_gridSide - 1) * 0.5f;
                const float phase = _time + float(i) * 0.16f;
                const glm::vec3 position{(float(x) - center) * _spacing,
                                         0.35f * std::sin(phase),
                                         (float(z) - center) * _spacing};
                const auto translation = glm::translate(glm::mat4(1.0f), position);
                const auto rotation = glm::rotate(glm::mat4(1.0f), phase * 0.4f, glm::vec3(0, 1, 0));
                _matrices[i] = glm::scale(translation * rotation, glm::vec3(0.38f));
            }
        }

        void onRender() override
        {
            using namespace Render;
            OpenGL::Commands::Viewport(0, 0, width(), height());
            OpenGL::Commands::Clear(ClearFlags::Color | ClearFlags::Depth);
            const auto viewProjection = glm::perspective(glm::radians(50.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("instanced", _instanced ? 1 : 0);
            _vao.Bind();

            // Both paths use the same matrices. Upload cost is intentionally
            // outside the measured draw-submission interval.
            if (_instanced)
                _instanceBuffer.Update(Core::Data{_matrices.data(), _matrices.size() * sizeof(glm::mat4)});

            const auto start = std::chrono::steady_clock::now();
            if (_instanced)
            {
                OpenGL::Commands::DrawIndexedInstanced(PrimitiveType::Triangles, _indexCount,
                    DataType::UInt, static_cast<uint32_t>(_matrices.size()));
                _drawCalls = 1;
            }
            else
            {
                for (size_t i = 0; i < _matrices.size(); ++i)
                {
                    _program.SetUniform("singleWorld", _matrices[i]);
                    _program.SetUniform("singleIndex", static_cast<int>(i));
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
                }
                _drawCalls = static_cast<uint32_t>(_matrices.size());
            }
            _submissionMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 225), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 33: Instanced Rendering");
            ImGui::Checkbox("Use instanced draw", &_instanced);
            ImGui::SliderInt("Grid side", &_gridSide, 1, maxGridSide);
            ImGui::Checkbox("Animate objects", &_animate);
            ImGui::Text("Instances: %zu   Draw calls: %u", _matrices.size(), _drawCalls);
            ImGui::Text("CPU draw submission: %.3f ms", _submissionMs);
            ImGui::TextWrapped("Submission timing excludes matrix generation, buffer upload and GPU execution.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look. I: switch mode.");
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (key == GLFW_KEY_I && action == GLFW_PRESS) _instanced = !_instanced;
        }

        void onCleanup() override
        {
            _vao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _instanceBuffer.Destroy(); _program.Destroy();
        }

    private:
        void createGeometry()
        {
            using namespace Render;
            using InstancingTutorial::Vertex;
            const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
            const std::array<glm::vec3, 6> tangents = {{{0,1,0}, {0,1,0}, {0,0,1}, {0,0,1}, {1,0,0}, {1,0,0}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n-u-v, n+u-v, n+u+v, n-u+v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (const auto& p : corners) vertices.push_back({p, n});
                indices.insert(indices.end(), {first, first+1, first+2, first, first+2, first+3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _indexBuffer.Create(); _indexBuffer.Storage(Core::MakeData(indices));
            _instanceBuffer.Create();
            _instanceBuffer.Storage(Core::Data{nullptr, sizeof(glm::mat4) * maxGridSide * maxGridSide}, GL_DYNAMIC_STORAGE_BIT);
            _vao.Create();
            _vao.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _vao.AttachVertices(1, _instanceBuffer, sizeof(glm::mat4));
            _vao.AttachIndices(_indexBuffer);
            _vao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position), 0});
            _vao.Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal), 0});
            for (uint32_t column = 0; column < 4; ++column)
                _vao.Attribute({2 + column, 4, DataType::Float, false,
                    static_cast<uint32_t>(column * sizeof(glm::vec4)), 1});
            _vao.BindingDivisor(1, 1);
        }

        static constexpr int maxGridSide = 30;
        Camera _camera{glm::vec3(0, 12, 22), glm::vec3(0, 1, 0), -90.0f, -28.0f, 8.0f, 0.12f};
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer, _instanceBuffer;
        Render::OpenGL::VertexArray _vao;
        Render::OpenGL::ShaderProgram _program;
        std::vector<glm::mat4> _matrices;
        uint32_t _indexCount{}, _drawCalls{};
        int _gridSide{12};
        float _spacing{1.25f}, _time{}, _submissionMs{};
        bool _instanced{true}, _animate{true};
    };
}
