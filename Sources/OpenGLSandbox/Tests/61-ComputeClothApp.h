#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

namespace Eugenix::ComputeClothTutorial
{
    inline constexpr std::string_view simulationShader = R"glsl(
#version 460 core
layout(local_size_x = 8, local_size_y = 8) in;

layout(std430, binding = 0) readonly buffer PositionInput { vec4 positionsIn[]; };
layout(std430, binding = 1) writeonly buffer PositionOutput { vec4 positionsOut[]; };
layout(std430, binding = 2) readonly buffer VelocityInput { vec4 velocitiesIn[]; };
layout(std430, binding = 3) writeonly buffer VelocityOutput { vec4 velocitiesOut[]; };

uniform int gridSize;
uniform float restLength;
uniform float deltaTime;
uniform float stiffness;
uniform float damping;
uniform float wind;

void addSpring(inout vec3 force, ivec2 neighbor, vec3 position, float rest)
{
    if (neighbor.x < 0 || neighbor.y < 0 || neighbor.x >= gridSize || neighbor.y >= gridSize)
    {
        return;
    }
    vec3 delta = positionsIn[neighbor.y * gridSize + neighbor.x].xyz - position;
    float lengthDelta = length(delta);
    if (lengthDelta > 0.00001)
    {
        force += stiffness * (lengthDelta - rest) * delta / lengthDelta;
    }
}

void main()
{
    ivec2 cell = ivec2(gl_GlobalInvocationID.xy);
    if (cell.x >= gridSize || cell.y >= gridSize)
    {
        return;
    }
    int index = cell.y * gridSize + cell.x;
    vec3 position = positionsIn[index].xyz;
    vec3 velocity = velocitiesIn[index].xyz;

    // Five fixed points along the top edge, including both corners.
    if (cell.y == 0 && (cell.x == 0 || cell.x == gridSize / 4 ||
                        cell.x == gridSize / 2 || cell.x == 3 * gridSize / 4 ||
                        cell.x == gridSize - 1))
    {
        positionsOut[index] = vec4(position, 1.0);
        velocitiesOut[index] = vec4(0.0);
        return;
    }

    const float mass = 0.1;
    vec3 force = vec3(0.0, -9.81 * mass, wind) - damping * velocity;
    addSpring(force, cell + ivec2(-1, 0), position, restLength);
    addSpring(force, cell + ivec2( 1, 0), position, restLength);
    addSpring(force, cell + ivec2(0, -1), position, restLength);
    addSpring(force, cell + ivec2(0,  1), position, restLength);
    float diagonal = restLength * 1.41421356237;
    addSpring(force, cell + ivec2(-1, -1), position, diagonal);
    addSpring(force, cell + ivec2( 1, -1), position, diagonal);
    addSpring(force, cell + ivec2(-1,  1), position, diagonal);
    addSpring(force, cell + ivec2( 1,  1), position, diagonal);

    velocity += force / mass * deltaTime;
    position += velocity * deltaTime;
    positionsOut[index] = vec4(position, 1.0);
    velocitiesOut[index] = vec4(velocity, 0.0);
}
)glsl";

    inline constexpr std::string_view normalShader = R"glsl(
#version 460 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(std430, binding = 0) readonly buffer Positions { vec4 positions[]; };
layout(std430, binding = 4) writeonly buffer Normals { vec4 normals[]; };
uniform int gridSize;

vec3 positionAt(int x, int y)
{
    return positions[clamp(y, 0, gridSize - 1) * gridSize + clamp(x, 0, gridSize - 1)].xyz;
}

void main()
{
    ivec2 cell = ivec2(gl_GlobalInvocationID.xy);
    if (cell.x >= gridSize || cell.y >= gridSize)
    {
        return;
    }
    vec3 right = positionAt(cell.x + 1, cell.y) - positionAt(cell.x - 1, cell.y);
    vec3 down = positionAt(cell.x, cell.y + 1) - positionAt(cell.x, cell.y - 1);
    vec3 n = cross(down, right);
    normals[cell.y * gridSize + cell.x] = vec4(dot(n, n) > 0.00000001 ? normalize(n) : vec3(0, 0, 1), 0.0);
}
)glsl";

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec4 position;
layout(location = 1) in vec4 normal;
uniform mat4 viewProjection;
uniform int gridSize;
out vec3 worldNormal;
out vec2 uv;

void main()
{
    worldNormal = normal.xyz;
    uv = vec2(gl_VertexID % gridSize, gl_VertexID / gridSize) / float(gridSize - 1);
    gl_Position = viewProjection * position;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldNormal;
in vec2 uv;
uniform int wireframePass;
out vec4 color;

void main()
{
    if (wireframePass != 0)
    {
        color = vec4(0.04, 0.06, 0.08, 1.0);
        return;
    }
    vec3 normal = normalize(gl_FrontFacing ? worldNormal : -worldNormal);
    float light = 0.3 + 0.7 * abs(dot(normal, normalize(vec3(0.5, 0.8, 1.0))));
    float checker = mod(floor(uv.x * 10.0) + floor(uv.y * 10.0), 2.0);
    vec3 fabric = mix(vec3(0.12, 0.39, 0.62), vec3(0.28, 0.68, 0.84), checker);
    color = vec4(fabric * light, 1.0);
}
)glsl";

    inline Render::OpenGL::ShaderProgram MakeComputeProgram(std::string_view source)
    {
        using namespace Render;
        auto stage = CreateStage(source, ShaderStageType::Compute);
        OpenGL::ShaderProgram program;
        try
        {
            program.Create();
            program.AttachStage(stage).Build();
            stage.Destroy();
            return program;
        }
        catch (...)
        {
            stage.Destroy();
            if (program.NativeHandle())
            {
                program.Destroy();
            }
            throw;
        }
    }
}

namespace Eugenix
{
    class OGLDevComputeCloth61App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _simulationProgram = ComputeClothTutorial::MakeComputeProgram(ComputeClothTutorial::simulationShader);
            _normalProgram = ComputeClothTutorial::MakeComputeProgram(ComputeClothTutorial::normalShader);
            _renderProgram = MakeShaderProgram(ComputeClothTutorial::vertexShader, ComputeClothTutorial::fragmentShader);
            createBuffers();
            resetCloth();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (!_paused)
            {
                _accumulator += std::clamp(deltaTime, 0.0f, fixedStep * maxSteps);
            }
        }

        void onRender() override
        {
            using namespace Render;

            int steps = 0;
            while (!_paused && _accumulator >= fixedStep && steps < maxSteps)
            {
                const int next = 1 - _current;
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _positions[_current].NativeHandle());
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, _positions[next].NativeHandle());
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, _velocities[_current].NativeHandle());
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, _velocities[next].NativeHandle());
                _simulationProgram.Bind();
                _simulationProgram.SetUniform("gridSize", gridSize);
                _simulationProgram.SetUniform("restLength", spacing);
                _simulationProgram.SetUniform("deltaTime", fixedStep);
                _simulationProgram.SetUniform("stiffness", _stiffness);
                _simulationProgram.SetUniform("damping", _damping);
                _simulationProgram.SetUniform("wind", _wind * (0.65f + 0.35f * std::sin(_time)));
                glDispatchCompute(groups, groups, 1);
                glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
                _current = next;
                _time += fixedStep;
                _accumulator -= fixedStep;
                ++steps;
            }

            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _positions[_current].NativeHandle());
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, _normals.NativeHandle());
            _normalProgram.Bind();
            _normalProgram.SetUniform("gridSize", gridSize);
            glDispatchCompute(groups, groups, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.06f, 0.08f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();
            _renderProgram.Bind();
            _renderProgram.SetUniform("viewProjection", viewProjection);
            _renderProgram.SetUniform("gridSize", gridSize);
            _vertexArray.AttachVertices(0, _positions[_current], sizeof(glm::vec4));
            _vertexArray.Bind();

            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            _renderProgram.SetUniform("wireframePass", 0);
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
            glDisable(GL_POLYGON_OFFSET_FILL);
            if (_wireframe)
            {
                glDepthFunc(GL_LEQUAL);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                _renderProgram.SetUniform("wireframePass", 1);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                glDepthFunc(GL_LESS);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400.0f, 220.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 61: Compute cloth");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Spring stiffness", &_stiffness, 500.0f, 2000.0f, "%.0f");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Damping", &_damping, 0.2f, 1.5f, "%.2f");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Wind force", &_wind, 0.0f, 1.0f, "%.2f");
            if (ImGui::Checkbox("Pause", &_paused))
            {
                _accumulator = 0.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset"))
            {
                resetCloth();
            }
            ImGui::Checkbox("Show triangles", &_wireframe);
            ImGui::TextUnformatted("Five points on the top edge are pinned.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            for (GLuint binding = 0; binding <= 4; ++binding)
            {
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, 0);
            }
            _vertexArray.Destroy();
            for (auto& buffer : _positions)
            {
                buffer.Destroy();
            }
            for (auto& buffer : _velocities)
            {
                buffer.Destroy();
            }
            _normals.Destroy();
            _indices.Destroy();
            _simulationProgram.Destroy();
            _normalProgram.Destroy();
            _renderProgram.Destroy();
        }

    private:
        void createBuffers()
        {
            using namespace Render;
            constexpr size_t bytes = gridSize * gridSize * sizeof(glm::vec4);
            for (auto& buffer : _positions)
            {
                buffer.Create();
                buffer.Storage({ nullptr, bytes }, GL_DYNAMIC_STORAGE_BIT);
            }
            for (auto& buffer : _velocities)
            {
                buffer.Create();
                buffer.Storage({ nullptr, bytes }, GL_DYNAMIC_STORAGE_BIT);
            }
            _normals.Create();
            _normals.Storage({ nullptr, bytes });

            std::vector<uint32_t> indices;
            indices.reserve((gridSize - 1) * (gridSize - 1) * 6);
            for (int y = 0; y < gridSize - 1; ++y)
            {
                for (int x = 0; x < gridSize - 1; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * gridSize + x);
                    const uint32_t b = a + gridSize;
                    indices.insert(indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _vertexArray.Create();
            _vertexArray.AttachVertices(0, _positions[0], sizeof(glm::vec4));
            _vertexArray.AttachVertices(1, _normals, sizeof(glm::vec4));
            _vertexArray.AttachIndices(_indices);
            _vertexArray.Attribute({ 0, 4, DataType::Float, false, 0, 0 });
            _vertexArray.Attribute({ 1, 4, DataType::Float, false, 0, 1 });
        }

        void resetCloth()
        {
            std::vector<glm::vec4> positions(gridSize * gridSize);
            const std::vector<glm::vec4> velocities(gridSize * gridSize, glm::vec4(0.0f));
            for (int y = 0; y < gridSize; ++y)
            {
                for (int x = 0; x < gridSize; ++x)
                {
                    const float u = float(x) / (gridSize - 1);
                    const float v = float(y) / (gridSize - 1);
                    const float z = 0.2f * std::sin(u * 3.14159265f) * std::sin(v * 3.14159265f);
                    positions[y * gridSize + x] = glm::vec4((u - 0.5f) * clothSize, 2.2f - v * clothSize, z, 1.0f);
                }
            }
            glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            for (auto& buffer : _positions)
            {
                buffer.Update(Core::MakeData(positions));
            }
            for (auto& buffer : _velocities)
            {
                buffer.Update(Core::MakeData(velocities));
            }
            _current = 0;
            _time = 0.0f;
            _accumulator = 0.0f;
        }

        static constexpr int gridSize = 32;
        static constexpr int groups = (gridSize + 7) / 8;
        static constexpr float clothSize = 4.5f;
        static constexpr float spacing = clothSize / (gridSize - 1);
        static constexpr float fixedStep = 1.0f / 1200.0f;
        static constexpr int maxSteps = 40;

        Camera _camera
        {
            glm::vec3(0.0f, -0.5f, 12.5f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            4.0f,
            0.12f
        };
        std::array<Render::OpenGL::Buffer, 2> _positions;
        std::array<Render::OpenGL::Buffer, 2> _velocities;
        Render::OpenGL::Buffer _normals;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _simulationProgram;
        Render::OpenGL::ShaderProgram _normalProgram;
        Render::OpenGL::ShaderProgram _renderProgram;
        uint32_t _indexCount{};
        int _current{};
        float _time{};
        float _accumulator{};
        float _stiffness{ 1000.0f };
        float _damping{ 0.6f };
        float _wind{ 0.35f };
        bool _paused{};
        bool _wireframe{};
    };
}
