#pragma once

#include <array>
#include <cstddef>
#include <string>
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

namespace Eugenix::LearnAdvancedGLSL
{
    // Two mat4 values have 16-byte aligned columns in std140.
    struct alignas(16) CameraMatrices
    {
        glm::mat4 projection{ 1.0f };
        glm::mat4 view{ 1.0f };
    };

    static_assert(sizeof(glm::mat4) == 64);
    static_assert(offsetof(CameraMatrices, view) == 64);
    static_assert(sizeof(CameraMatrices) == 128);

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core

layout(location = 0) in vec3 position;

layout(std140, binding = 0) uniform Matrices
{
    mat4 projection;
    mat4 view;
};

uniform mat4 model;

out VertexData
{
    vec3 vertexColor;
} vertexOut;

void main()
{
    int id = gl_VertexID % 3;
    vertexOut.vertexColor = id == 0 ? vec3(1.0, 0.1, 0.1) :
                            id == 1 ? vec3(0.1, 1.0, 0.1) : vec3(0.1, 0.1, 1.0);
    gl_Position = projection * view * model * vec4(position, 1.0);
}
)glsl";

    // PROGRAM_COLOR differs between programs, while Matrices is shared.
    inline constexpr std::string_view fragmentBody = R"glsl(

in VertexData
{
    vec3 vertexColor;
} fragmentIn;

uniform int viewMode;
uniform vec2 viewportSize;

out vec4 color;

void main()
{
    vec3 result = PROGRAM_COLOR;

    if (viewMode == 1)
    {
        result = gl_FrontFacing ? vec3(0.2, 0.85, 0.35) : vec3(0.95, 0.25, 0.15);
    }
    else if (viewMode == 2)
    {
        result = vec3(gl_FragCoord.xy / viewportSize, 0.25);
    }
    else if (viewMode == 3)
    {
        // Visualization only: gl_FragCoord.z remains nonlinear perspective depth.
        float value = clamp((1.0 - gl_FragCoord.z) * 40.0, 0.0, 1.0);
        result = vec3(value);
    }
    else if (viewMode == 4)
    {
        result = fragmentIn.vertexColor;
    }

    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLAdvancedGLSLApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            createPrograms();
            createGeometry();
            createCameraBuffer();

            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());

            if (_animate)
            {
                _angle += deltaTime * 0.7f;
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
            glFrontFace(GL_CCW);
            glClearColor(0.04f, 0.06f, 0.09f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            LearnAdvancedGLSL::CameraMatrices matrices;
            matrices.projection = glm::perspective(
                glm::radians(_fieldOfView),
                float(width()) / float(height()),
                0.1f,
                100.0f
            );
            matrices.view = _camera.CalculateViewMatrix();

            // Update one UBO; both independent programs use binding point 0.
            _cameraBuffer.Update(Core::MakeData(&matrices));
            glBindBufferBase(GL_UNIFORM_BUFFER, 0, _cameraBuffer.NativeHandle());

            _vertexArray.Bind();
            drawPanel(_programA, glm::vec3(-1.25f,  1.05f, 0.0f), false);
            drawPanel(_programB, glm::vec3( 1.25f,  1.05f, 0.0f), true);
            drawPanel(_programB, glm::vec3(-1.25f, -1.05f, 0.0f), true);
            drawPanel(_programA, glm::vec3( 1.25f, -1.05f, 0.0f), false);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Advanced GLSL");

            const char* modes[] =
            {
                "Program colors",
                "Front / back faces",
                "Fragment coordinates",
                "Fragment depth",
                "Vertex ID colors"
            };

            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Field of view", &_fieldOfView, 30.0f, 75.0f);
            ImGui::Checkbox("Animate rotation", &_animate);
            ImGui::TextUnformatted("Front = green; back = red.");
            ImGui::TextUnformatted("Both programs use the same camera UBO.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
            _vertexArray.Destroy();
            _vertexBuffer.Destroy();
            _cameraBuffer.Destroy();
            _programA.Destroy();
            _programB.Destroy();
        }

    private:
        void createPrograms()
        {
            const std::string fragmentA =
                "#version 460 core\n#define PROGRAM_COLOR vec3(0.18, 0.60, 0.92)\n" +
                std::string(LearnAdvancedGLSL::fragmentBody);
            const std::string fragmentB =
                "#version 460 core\n#define PROGRAM_COLOR vec3(0.95, 0.50, 0.12)\n" +
                std::string(LearnAdvancedGLSL::fragmentBody);

            _programA = MakeShaderProgram(LearnAdvancedGLSL::vertexShader, fragmentA);
            _programB = MakeShaderProgram(LearnAdvancedGLSL::vertexShader, fragmentB);
        }

        void createGeometry()
        {
            using namespace Render;

            const std::array<glm::vec3, 6> vertices =
            {{
                { -0.75f, -0.65f, 0.0f },
                {  0.75f, -0.65f, 0.0f },
                {  0.75f,  0.65f, 0.0f },
                { -0.75f, -0.65f, 0.0f },
                {  0.75f,  0.65f, 0.0f },
                { -0.75f,  0.65f, 0.0f }
            }};

            _vertexBuffer.Create();
            _vertexBuffer.Storage({ vertices.data(), sizeof(vertices) });

            _vertexArray.Create();
            _vertexArray.AttachVertices(0, _vertexBuffer, sizeof(glm::vec3));
            _vertexArray.Attribute({ 0, 3, DataType::Float, false, 0 });
        }

        void createCameraBuffer()
        {
            _cameraBuffer.Create();
            _cameraBuffer.Storage(
                { nullptr, sizeof(LearnAdvancedGLSL::CameraMatrices) },
                GL_DYNAMIC_STORAGE_BIT
            );
        }

        void drawPanel(
            Render::OpenGL::ShaderProgram& program,
            const glm::vec3& position,
            bool backFace
        )
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            const float rotation = _angle + (backFace ? glm::pi<float>() : 0.0f);
            model = glm::rotate(model, rotation, glm::vec3(0.0f, 1.0f, 0.0f));

            program.Bind();
            program.SetUniform("model", model);
            program.SetUniform("viewMode", _viewMode);
            program.SetUniform("viewportSize", glm::vec2(float(width()), float(height())));

            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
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
        Render::OpenGL::Buffer _cameraBuffer;
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _programA;
        Render::OpenGL::ShaderProgram _programB;
        float _fieldOfView{ 45.0f };
        float _angle{};
        int _viewMode{};
        bool _animate{};
    };
}
