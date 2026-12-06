#pragma once

#include <array>
#include <cmath>
#include <cstddef>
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

namespace Eugenix::LearnHeightmap
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
    };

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

    inline float sampleHeight(float x, float z)
    {
        return 2.4f * std::exp(-(x * x + z * z) / 80.0f)
            + 0.45f * std::sin(x * 0.55f) * std::cos(z * 0.45f)
            + 0.12f * std::sin(x * 1.7f + z * 1.2f);
    }
}

namespace Eugenix
{
    class LearnOpenGLHeightmapApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnHeightmap::vertex, LearnHeightmap::fragment);
            createTerrain();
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
        void createTerrain()
        {
            using LearnHeightmap::Vertex;
            constexpr float extent = 15.0f;
            constexpr float step = 2.0f * extent / (gridSize - 1);
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int z = 0; z < gridSize; ++z)
            {
                for (int x = 0; x < gridSize; ++x)
                {
                    const float px = -extent + x * step;
                    const float pz = -extent + z * step;
                    const float dx = (LearnHeightmap::sampleHeight(px + step, pz) -
                        LearnHeightmap::sampleHeight(px - step, pz)) / (2.0f * step);
                    const float dz = (LearnHeightmap::sampleHeight(px, pz + step) -
                        LearnHeightmap::sampleHeight(px, pz - step)) / (2.0f * step);
                    vertices.push_back({
                        { px, LearnHeightmap::sampleHeight(px, pz), pz },
                        glm::normalize(glm::vec3(-dx, 1.0f, -dz))
                    });
                }
            }
            for (int z = 0; z < gridSize - 1; ++z)
            {
                for (int x = 0; x < gridSize - 1; ++x)
                {
                    const uint32_t a = uint32_t(z * gridSize + x);
                    const uint32_t b = a + gridSize;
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
        }

        static constexpr int gridSize = 97;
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
