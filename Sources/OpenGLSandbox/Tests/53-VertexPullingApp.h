#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::VertexPullingTutorial
{
    // vec4 fields keep the C++ layout identical to GLSL std430 on all supported GLM configurations.
    struct alignas(16) Vertex
    {
        glm::vec4 position;
        glm::vec4 color;
    };

    static_assert(sizeof(glm::vec4) == 16);
    static_assert(offsetof(Vertex, color) == 16);
    static_assert(sizeof(Vertex) == 32);

    inline constexpr std::string_view attributeVertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec4 position;
layout(location = 1) in vec4 color;

uniform mat4 transform;
uniform int selectedVertex;
out vec3 vertexColor;

void main()
{
    vertexColor = gl_VertexID == selectedVertex ? vec3(1.0) : color.rgb;
    gl_Position = transform * position;
}
)glsl";

    inline constexpr std::string_view pullingVertexShader = R"glsl(
#version 460 core
struct Vertex
{
    vec4 position;
    vec4 color;
};

layout(std430, binding = 0) readonly buffer Vertices
{
    Vertex vertices[];
};

uniform mat4 transform;
uniform int selectedVertex;
out vec3 vertexColor;

void main()
{
    Vertex vertex = vertices[gl_VertexID];
    vertexColor = gl_VertexID == selectedVertex ? vec3(1.0) : vertex.color.rgb;
    gl_Position = transform * vertex.position;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 vertexColor;
out vec4 color;

void main()
{
    color = vec4(vertexColor, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevVertexPulling53App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace Render;
            using VertexPullingTutorial::Vertex;

            const std::array<Vertex, 4> vertices =
            {{
                { { -1.0f, -1.0f, 0.0f, 1.0f }, { 0.95f, 0.20f, 0.20f, 1.0f } },
                { {  1.0f, -1.0f, 0.0f, 1.0f }, { 0.20f, 0.85f, 0.30f, 1.0f } },
                { {  1.0f,  1.0f, 0.0f, 1.0f }, { 0.20f, 0.45f, 1.00f, 1.0f } },
                { { -1.0f,  1.0f, 0.0f, 1.0f }, { 1.00f, 0.70f, 0.15f, 1.0f } }
            }};
            const std::array<uint32_t, 6> indices = { 0, 1, 2, 0, 2, 3 };

            _vertexBuffer.Create();
            _vertexBuffer.Storage({ vertices.data(), sizeof(vertices) });
            _indexBuffer.Create();
            _indexBuffer.Storage({ indices.data(), sizeof(indices) });

            _attributeArray.Create();
            _attributeArray.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _attributeArray.AttachIndices(_indexBuffer);
            _attributeArray.Attribute({ 0, 4, DataType::Float, false, offsetof(Vertex, position) });
            _attributeArray.Attribute({ 1, 4, DataType::Float, false, offsetof(Vertex, color) });

            // Core profile still needs a VAO; only the element buffer belongs to this one.
            _pullingArray.Create();
            _pullingArray.AttachIndices(_indexBuffer);

            _attributeProgram = MakeShaderProgram(
                VertexPullingTutorial::attributeVertexShader,
                VertexPullingTutorial::fragmentShader
            );
            _pullingProgram = MakeShaderProgram(
                VertexPullingTutorial::pullingVertexShader,
                VertexPullingTutorial::fragmentShader
            );
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());

            if (_rotate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        void onRender() override
        {
            using namespace Render;

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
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

            drawPanel(_attributeProgram, _attributeArray, viewProjection, -1.45f);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _vertexBuffer.NativeHandle());
            drawPanel(_pullingProgram, _pullingArray, viewProjection, 1.45f);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 160.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 53: Vertex Pulling");
            ImGui::TextUnformatted("Left: vertex attributes. Right: SSBO pulling.");
            ImGui::TextUnformatted("Both use the same vertex and index buffers.");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderInt("Vertex ID (-1: none)", &_selectedVertex, -1, 3);
            ImGui::Checkbox("Rotate", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            _attributeArray.Destroy();
            _pullingArray.Destroy();
            _vertexBuffer.Destroy();
            _indexBuffer.Destroy();
            _attributeProgram.Destroy();
            _pullingProgram.Destroy();
        }

    private:
        void drawPanel(
            Render::OpenGL::ShaderProgram& program,
            Render::OpenGL::VertexArray& vertexArray,
            const glm::mat4& viewProjection,
            float x
        )
        {
            using namespace Render;

            const auto model = glm::translate(glm::mat4(1.0f), glm::vec3(x, 0.0f, 0.0f)) *
                glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0.0f, 1.0f, 0.0f));
            program.Bind();
            program.SetUniform("transform", viewProjection * model);
            program.SetUniform("selectedVertex", _selectedVertex);
            vertexArray.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, 6, DataType::UInt);
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 7.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertexBuffer;
        Render::OpenGL::Buffer _indexBuffer;
        Render::OpenGL::VertexArray _attributeArray;
        Render::OpenGL::VertexArray _pullingArray;
        Render::OpenGL::ShaderProgram _attributeProgram;
        Render::OpenGL::ShaderProgram _pullingProgram;
        float _angle{};
        int _selectedVertex{ -1 };
        bool _rotate{};
    };
}
