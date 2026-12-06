#pragma once

#include <algorithm>
#include <array>
#include <stdexcept>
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
#include "TutorialSupport/TessellationProgram.h"

namespace Eugenix::QuadTessellationTutorial
{
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;

void main()
{
    gl_Position = vec4(position, 1.0);
}
)glsl";

    inline constexpr std::string_view controlShader = R"glsl(
#version 460 core
layout(vertices = 4) out;

uniform float outerLeft;
uniform float outerBottom;
uniform float outerRight;
uniform float outerTop;
uniform float innerHorizontal;
uniform float innerVertical;

void main()
{
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    if (gl_InvocationID == 0)
    {
        gl_TessLevelOuter[0] = outerLeft;
        gl_TessLevelOuter[1] = outerBottom;
        gl_TessLevelOuter[2] = outerRight;
        gl_TessLevelOuter[3] = outerTop;
        gl_TessLevelInner[0] = innerHorizontal;
        gl_TessLevelInner[1] = innerVertical;
    }
}
)glsl";

    inline constexpr std::string_view evaluationBody = R"glsl(

uniform mat4 viewProjection;
out vec2 uv;

void main()
{
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;
    vec4 bottom = mix(gl_in[0].gl_Position, gl_in[1].gl_Position, u);
    vec4 top = mix(gl_in[3].gl_Position, gl_in[2].gl_Position, u);
    vec4 position = mix(bottom, top, v);
    uv = vec2(u, v);
    gl_Position = viewProjection * position;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec2 uv;
uniform int wireframePass;
out vec4 color;

void main()
{
    vec3 surface = mix(vec3(0.12, 0.35, 0.60), vec3(0.40, 0.75, 0.75), uv.y);
    color = wireframePass != 0 ? vec4(0.03, 0.04, 0.06, 1.0) : vec4(surface, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevQuadTessellation51App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            GLint maxPatchVertices = 0;
            GLint maxLevel = 0;
            glGetIntegerv(GL_MAX_PATCH_VERTICES, &maxPatchVertices);
            glGetIntegerv(GL_MAX_TESS_GEN_LEVEL, &maxLevel);
            if (maxPatchVertices < 4 || maxLevel < 2)
            {
                throw std::runtime_error("Four-point tessellation patches are not supported");
            }
            _maxLevel = static_cast<float>(std::min(maxLevel, 32));

            const std::array<const char*, 3> layouts =
            {
                "layout(quads, equal_spacing, ccw) in;\n",
                "layout(quads, fractional_even_spacing, ccw) in;\n",
                "layout(quads, fractional_odd_spacing, ccw) in;\n"
            };
            for (size_t i = 0; i < layouts.size(); ++i)
            {
                const std::string evaluation = std::string("#version 460 core\n") +
                    layouts[i] + std::string(QuadTessellationTutorial::evaluationBody);
                Tutorial::BuildTessellationProgram(
                    _programs[i],
                    QuadTessellationTutorial::vertexShader,
                    QuadTessellationTutorial::controlShader,
                    evaluation,
                    QuadTessellationTutorial::fragmentShader
                );
            }

            const std::array<glm::vec3, 4> vertices =
            {{
                { -2.0f, -2.0f, 0.0f },
                {  2.0f, -2.0f, 0.0f },
                {  2.0f,  2.0f, 0.0f },
                { -2.0f,  2.0f, 0.0f }
            }};
            _vertexBuffer.Create();
            _vertexBuffer.Storage({ vertices.data(), sizeof(vertices) });
            _vertexArray.Create();
            _vertexArray.AttachVertices(0, _vertexBuffer, sizeof(glm::vec3));
            _vertexArray.Attribute({ 0, 3, Render::DataType::Float, false, 0 });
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

            auto& program = _programs[_spacing];
            program.Bind();
            program.SetUniform("viewProjection", viewProjection);
            program.SetUniform("outerLeft", _outer[0]);
            program.SetUniform("outerBottom", _outer[1]);
            program.SetUniform("outerRight", _outer[2]);
            program.SetUniform("outerTop", _outer[3]);
            program.SetUniform("innerHorizontal", _inner[0]);
            program.SetUniform("innerVertical", _inner[1]);
            _vertexArray.Bind();
            OpenGL::Commands::PatchVertices(4);

            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            program.SetUniform("wireframePass", 0);
            OpenGL::Commands::DrawVertices(PrimitiveType::Patches, 4);
            glDisable(GL_POLYGON_OFFSET_FILL);

            if (_wireframe)
            {
                glDepthFunc(GL_LEQUAL);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                program.SetUniform("wireframePass", 1);
                OpenGL::Commands::DrawVertices(PrimitiveType::Patches, 4);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                glDepthFunc(GL_LESS);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 315.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 51: Quad Tessellation");

            const char* spacingModes[] =
            {
                "Equal spacing",
                "Fractional even",
                "Fractional odd"
            };
            ImGui::Combo("Spacing", &_spacing, spacingModes, IM_ARRAYSIZE(spacingModes));
            ImGui::SliderFloat("Outer left", &_outer[0], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer bottom", &_outer[1], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer right", &_outer[2], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer top", &_outer[3], 0.0f, _maxLevel);
            ImGui::SliderFloat("Inner horizontal", &_inner[0], 1.0f, _maxLevel);
            ImGui::SliderFloat("Inner vertical", &_inner[1], 1.0f, _maxLevel);
            ImGui::Checkbox("Show generated triangles", &_wireframe);
            ImGui::TextUnformatted("Outer level 0 discards the patch.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _vertexArray.Destroy();
            _vertexBuffer.Destroy();
            for (auto& program : _programs)
            {
                if (program.NativeHandle())
                {
                    program.Destroy();
                }
            }
        }

    private:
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
        Render::OpenGL::VertexArray _vertexArray;
        std::array<Render::OpenGL::ShaderProgram, 3> _programs;
        std::array<float, 4> _outer{ 6.0f, 6.0f, 6.0f, 6.0f };
        std::array<float, 2> _inner{ 6.0f, 6.0f };
        float _maxLevel{ 32.0f };
        int _spacing{};
        bool _wireframe{ true };
    };
}
