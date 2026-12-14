#pragma once
#include "SandboxCommon/Math/Heightmap.h"

#include <cstdint>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "GeometryUpload.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnHeightmap
{
    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 viewProjection;
uniform float heightScale;
out vec3 worldNormal;
out float height;
void main()
{
    vec3 displaced = vec3(position.x, position.y * heightScale, position.z);
    worldNormal = normalize(vec3(normal.x * heightScale, normal.y, normal.z * heightScale));
    height = position.y;
    gl_Position = viewProjection * vec4(displaced, 1.0);
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 worldNormal;
in float height;
uniform int wireframePass;
out vec4 color;
void main()
{
    float light = 0.25 + 0.75 * max(dot(normalize(worldNormal), normalize(vec3(0.5, 1.0, 0.3))), 0.0);
    vec3 ground = mix(vec3(0.10, 0.25, 0.10), vec3(0.65, 0.60, 0.48), smoothstep(0.1, 2.0, height));
    color = vec4(wireframePass != 0 ? vec3(0.03) : ground * light, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLHeightmapApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnHeightmap::vertex, LearnHeightmap::fragment);
            if (!Tutorial::UploadGeometry(Sandbox::Heightmap::CreateTerrain(), Geometry::VertexFormat::PositionNormal,
                                          _array, _vertices, _indices, _indexCount))
                return false;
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
            if (width() <= 0 || height() <= 0) return;
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f
            ) * _camera.CalculateViewMatrix();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.035f, 0.055f, 0.08f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("heightScale", _heightScale);
            _program.SetUniform("wireframePass", false);
            _array.Bind();
            if (_wireframe)
            {
                glEnable(GL_POLYGON_OFFSET_FILL);
                glPolygonOffset(1.0f, 1.0f);
            }
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
            if (_wireframe)
            {
                glDisable(GL_POLYGON_OFFSET_FILL);
                glDepthFunc(GL_LEQUAL);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                _program.SetUniform("wireframePass", true);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                glDepthFunc(GL_LESS);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 160), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: CPU Heightmap");
            ImGui::SliderFloat("Height scale", &_heightScale, 0.0f, 3.0f);
            ImGui::Checkbox("Wireframe", &_wireframe);
            constexpr int gridSize = Sandbox::Heightmap::GridSize;
            ImGui::Text("CPU grid: %d x %d; triangles: %u", gridSize, gridSize, _indexCount / 3);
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
        Camera _camera { glm::vec3(0, 10, 24), glm::vec3(0, 1, 0), -90.0f, -22.0f, 8.0f, 0.12f };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        uint32_t _indexCount{};
        float _heightScale{ 1.0f };
        bool _wireframe{};
    };
}
