#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::IndirectRenderingTutorial
{
    struct DrawCommand
    {
        uint32_t count;
        uint32_t instanceCount;
        uint32_t firstIndex;
        int32_t baseVertex;
        uint32_t baseInstance;
    };

    static_assert(sizeof(DrawCommand) == 20);
    static_assert(offsetof(DrawCommand, firstIndex) == 8);
    static_assert(offsetof(DrawCommand, baseVertex) == 12);
    static_assert(offsetof(DrawCommand, baseInstance) == 16);

    struct alignas(16) ObjectData
    {
        glm::mat4 model;
        glm::vec4 color;
    };

    static_assert(sizeof(glm::mat4) == 64);
    static_assert(offsetof(ObjectData, color) == 64);
    static_assert(sizeof(ObjectData) == 80);

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;

struct ObjectData
{
    mat4 model;
    vec4 color;
};
layout(std430, binding = 0) readonly buffer Objects
{
    ObjectData objects[];
};

uniform mat4 viewProjection;
uniform int useIndirect;
uniform int directObjectIndex;
out vec3 worldPosition;
flat out vec3 objectColor;

void main()
{
    int objectIndex = useIndirect != 0 ? gl_DrawID : directObjectIndex;
    ObjectData object = objects[objectIndex];
    vec4 world = object.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    objectColor = object.color.rgb;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
flat in vec3 objectColor;
out vec4 color;

void main()
{
    vec3 normal = normalize(cross(dFdx(worldPosition), dFdy(worldPosition)));
    vec3 light = normalize(vec3(0.5, 1.0, 0.7));
    float diffuse = abs(dot(normal, light));
    color = vec4(objectColor * (0.32 + 0.68 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevIndirectRendering58App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(
                IndirectRenderingTutorial::vertexShader,
                IndirectRenderingTutorial::fragmentShader
            );
            createGeometry();
            createDrawCommands();
            updateObjects();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time += deltaTime;
            }
            updateObjects();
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
            glClearColor(0.06f, 0.08f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            _objects.Update({ _objectData.data(), sizeof(_objectData) });
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _objects.NativeHandle());
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("useIndirect", _indirect ? 1 : 0);
            _vertexArray.Bind();

            if (_indirect)
            {
                glBindBuffer(GL_DRAW_INDIRECT_BUFFER, _drawCommands.NativeHandle());
                glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr, _drawCount, 0);
                glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            }
            else
            {
                for (int i = 0; i < _drawCount; ++i)
                {
                    const auto& command = _commands[i];
                    const auto offset = static_cast<uintptr_t>(command.firstIndex) * sizeof(uint32_t);
                    _program.SetUniform("directObjectIndex", i);
                    glDrawElementsBaseVertex(
                        GL_TRIANGLES,
                        static_cast<GLsizei>(command.count),
                        GL_UNSIGNED_INT,
                        reinterpret_cast<const void*>(offset),
                        command.baseVertex
                    );
                }
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(405.0f, 180.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 58: Indirect rendering");
            ImGui::Checkbox("Multi-draw indirect", &_indirect);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderInt("Objects", &_drawCount, 1, maxDraws);
            ImGui::Checkbox("Animate", &_animate);
            ImGui::Text("Draw commands: %d", _drawCount);
            ImGui::Text("Draw API calls: %d", _indirect ? 1 : _drawCount);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            _vertexArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _objects.Destroy();
            _drawCommands.Destroy();
            _program.Destroy();
        }

    private:
        void createGeometry()
        {
            using namespace Render;

            // Both meshes share a vertex buffer and an index buffer. Pyramid
            // indices start at zero and use baseVertex to address its vertices.
            const std::array<glm::vec3, 13> vertices =
            {{
                { -0.5f, -0.5f, -0.5f }, { 0.5f, -0.5f, -0.5f },
                {  0.5f,  0.5f, -0.5f }, { -0.5f, 0.5f, -0.5f },
                { -0.5f, -0.5f,  0.5f }, { 0.5f, -0.5f,  0.5f },
                {  0.5f,  0.5f,  0.5f }, { -0.5f, 0.5f,  0.5f },
                { -0.6f, -0.5f, -0.6f }, { 0.6f, -0.5f, -0.6f },
                {  0.6f, -0.5f,  0.6f }, { -0.6f, -0.5f,  0.6f },
                {  0.0f,  0.7f,  0.0f }
            }};
            const std::array<uint32_t, 54> indices =
            {{
                0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
                0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5,
                3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4,
                0, 2, 1, 0, 3, 2, 0, 1, 4,
                1, 2, 4, 2, 3, 4, 3, 0, 4
            }};
            _vertices.Create();
            _vertices.Storage({ vertices.data(), sizeof(vertices) });
            _indices.Create();
            _indices.Storage({ indices.data(), sizeof(indices) });
            _vertexArray.Create();
            _vertexArray.AttachVertices(0, _vertices, sizeof(glm::vec3));
            _vertexArray.AttachIndices(_indices);
            _vertexArray.Attribute({ 0, 3, DataType::Float, false, 0 });
        }

        void createDrawCommands()
        {
            for (int i = 0; i < maxDraws; ++i)
            {
                const bool pyramid = (i % 2) != 0;
                _commands[i] = pyramid
                    ? IndirectRenderingTutorial::DrawCommand{ 18, 1, 36, 8, 0 }
                    : IndirectRenderingTutorial::DrawCommand{ 36, 1, 0, 0, 0 };
            }
            _drawCommands.Create();
            _drawCommands.Storage({ _commands.data(), sizeof(_commands) });
            _objects.Create();
            _objects.Storage({ nullptr, sizeof(_objectData) }, GL_DYNAMIC_STORAGE_BIT);
        }

        void updateObjects()
        {
            const std::array<glm::vec4, 4> palette =
            {{
                { 0.24f, 0.62f, 0.92f, 1.0f },
                { 0.95f, 0.51f, 0.20f, 1.0f },
                { 0.38f, 0.78f, 0.45f, 1.0f },
                { 0.77f, 0.45f, 0.80f, 1.0f }
            }};
            for (int i = 0; i < maxDraws; ++i)
            {
                const int x = i % gridSide;
                const int z = i / gridSide;
                const float phase = _time * 0.7f + float(i) * 0.17f;
                const glm::vec3 position(
                    (float(x) - 4.5f) * 1.8f,
                    0.25f * std::sin(phase),
                    (float(z) - 4.5f) * 1.8f
                );
                _objectData[i].model = glm::translate(glm::mat4(1.0f), position) *
                    glm::rotate(glm::mat4(1.0f), phase * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                _objectData[i].color = palette[(x + z) % palette.size()];
            }
        }

        static constexpr int gridSide = 10;
        static constexpr int maxDraws = gridSide * gridSide;

        Camera _camera
        {
            glm::vec3(0.0f, 13.0f, 23.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            -28.0f,
            6.0f,
            0.12f
        };
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::Buffer _objects;
        Render::OpenGL::Buffer _drawCommands;
        Render::OpenGL::ShaderProgram _program;
        std::array<IndirectRenderingTutorial::DrawCommand, maxDraws> _commands{};
        std::array<IndirectRenderingTutorial::ObjectData, maxDraws> _objectData{};
        int _drawCount{ maxDraws };
        float _time{};
        bool _indirect{ true };
        bool _animate{ true };
    };
}
