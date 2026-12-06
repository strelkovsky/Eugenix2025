#pragma once

#include <algorithm>
#include <array>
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
#include "Render/Utils/TriangleAdjacency.h"
#include "TestUtils.h"

namespace Eugenix
{
    namespace SilhouetteTutorial
    {
        struct Vertex { glm::vec3 position; glm::vec3 normal; };

        // Both passes use the same positions and world matrix.
        inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 world;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec3 worldNormal;
void main() {
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(world))) * normal;
    gl_Position = viewProjection * p;
}
)glsl";
        inline constexpr std::string_view surfaceFragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 lightPosition;
uniform vec3 objectColor;
uniform int unlit;
out vec4 color;
void main() {
    float diffuse = max(dot(normalize(worldNormal), normalize(lightPosition - worldPosition)), 0.0);
    color = vec4(objectColor * (unlit != 0 ? 1.0 : 0.18 + 0.82 * diffuse), 1.0);
}
)glsl";
        // Input order: triangle vertex, opposite vertex of its neighbor, ...
        inline constexpr std::string_view silhouetteGeometryShader = R"glsl(
#version 460 core
layout(triangles_adjacency) in;
layout(line_strip, max_vertices = 6) out;
in vec3 worldPosition[];
uniform vec3 lightPosition;
void edge(int a, int b, int opposite) {
    vec3 n = cross(worldPosition[a] - worldPosition[b],
                   worldPosition[opposite] - worldPosition[b]);
    if (dot(n, lightPosition - worldPosition[b]) <= 0.0) {
        gl_Position = gl_in[a].gl_Position; EmitVertex();
        gl_Position = gl_in[b].gl_Position; EmitVertex();
        EndPrimitive();
    }
}
void main() {
    vec3 n = cross(worldPosition[2] - worldPosition[0],
                   worldPosition[4] - worldPosition[0]);
    if (dot(n, lightPosition - worldPosition[0]) > 0.00001) {
        edge(0, 2, 1);
        edge(2, 4, 3);
        edge(4, 0, 5);
    }
}
)glsl";
        inline constexpr std::string_view silhouetteFragmentShader = R"glsl(
#version 460 core
out vec4 color;
void main() { color = vec4(1.0, 0.05, 0.015, 1.0); }
)glsl";

        inline void BuildProgram(Render::OpenGL::ShaderProgram& program,
                                 std::string_view vertex, std::string_view fragment,
                                 std::string_view geometry = {})
        {
            using namespace Render;
            OpenGL::ShaderStage vs{ShaderStageType::Vertex};
            OpenGL::ShaderStage fs{ShaderStageType::Fragment};
            OpenGL::ShaderStage gs{ShaderStageType::Geometry};
            const auto cleanup = [&] {
                if (vs.NativeHandle()) vs.Destroy();
                if (fs.NativeHandle()) fs.Destroy();
                if (gs.NativeHandle()) gs.Destroy();
            };
            try
            {
                vs.Create(); vs.CompileGLSL(vertex);
                fs.Create(); fs.CompileGLSL(fragment);
                if (!geometry.empty()) { gs.Create(); gs.CompileGLSL(geometry); }
                program.Create();
                program.AttachStage(vs).AttachStage(fs);
                if (!geometry.empty()) program.AttachStage(gs);
                program.Build();
                cleanup();
            }
            catch (...)
            {
                cleanup();
                if (program.NativeHandle()) program.Destroy();
                throw;
            }
        }
    }

    class OGLDevSilhouetteApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace SilhouetteTutorial;
            BuildProgram(_surfaceProgram, vertexShader, surfaceFragmentShader);
            BuildProgram(_silhouetteProgram, vertexShader, silhouetteFragmentShader, silhouetteGeometryShader);
            createCube();
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            GLfloat range[2]{};
            glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, range);
            _lineWidth = std::clamp(3.0f, range[0], range[1]);
            glClearColor(0.055f, 0.07f, 0.10f, 1.0f);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotateObject) _angle += deltaTime * 0.35f;
            if (_animateLight)
            {
                _lightAngle += deltaTime * 0.7f;
                _lightPosition = {3.0f * std::cos(_lightAngle), 2.5f, 3.0f * std::sin(_lightAngle)};
            }
        }

        void onRender() override
        {
            using namespace Render;
            OpenGL::Commands::Viewport(0, 0, width(), height());
            OpenGL::Commands::Clear(ClearFlags::Color | ClearFlags::Depth);
            const glm::mat4 viewProjection = glm::perspective(glm::radians(45.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            const glm::mat4 world = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));

            // Offset the filled surface to reduce z-fighting with its silhouette.
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            _surfaceProgram.Bind();
            _surfaceProgram.SetUniform("viewProjection", viewProjection);
            _surfaceProgram.SetUniform("world", world);
            _surfaceProgram.SetUniform("lightPosition", _lightPosition);
            _surfaceProgram.SetUniform("objectColor", glm::vec3(0.38f, 0.58f, 0.78f));
            _surfaceProgram.SetUniform("unlit", 0);
            _surfaceVao.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _triangleIndexCount, DataType::UInt);
            glDisable(GL_POLYGON_OFFSET_FILL);

            if (_showSilhouette)
            {
                glDepthFunc(GL_LEQUAL);
                glLineWidth(_lineWidth);
                _silhouetteProgram.Bind();
                _silhouetteProgram.SetUniform("viewProjection", viewProjection);
                _silhouetteProgram.SetUniform("world", world);
                _silhouetteProgram.SetUniform("lightPosition", _lightPosition);
                _adjacencyVao.Bind();
                OpenGL::Commands::DrawIndexed(PrimitiveType::TrianglesAdjacency, _adjacencyIndexCount, DataType::UInt);
                glLineWidth(1.0f);
                glDepthFunc(GL_LESS);
            }

            // A small unlit cube makes the moving light's position visible.
            _surfaceProgram.Bind();
            _surfaceProgram.SetUniform("world", glm::scale(glm::translate(glm::mat4(1.0f), _lightPosition), glm::vec3(0.10f)));
            _surfaceProgram.SetUniform("objectColor", glm::vec3(1.0f, 0.83f, 0.3f));
            _surfaceProgram.SetUniform("unlit", 1);
            _surfaceVao.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _triangleIndexCount, DataType::UInt);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(385.0f, 195.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 39: Silhouette Detection");
            ImGui::TextWrapped("Red edges separate faces oriented toward and away from the point light.");
            ImGui::Checkbox("Show silhouette", &_showSilhouette);
            ImGui::Checkbox("Animate light", &_animateLight);
            if (ImGui::SliderFloat3("Light position", &_lightPosition.x, -5.0f, 5.0f)) _animateLight = false;
            ImGui::Checkbox("Rotate object", &_rotateObject);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::TextUnformatted("Tab: toggle silhouette. P: pause light.");
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action != GLFW_PRESS) return;
            if (key == GLFW_KEY_TAB) _showSilhouette = !_showSilhouette;
            if (key == GLFW_KEY_P) _animateLight = !_animateLight;
        }

        void onCleanup() override
        {
            _surfaceVao.Destroy(); _adjacencyVao.Destroy();
            _vertexBuffer.Destroy(); _triangleBuffer.Destroy(); _adjacencyBuffer.Destroy();
            _surfaceProgram.Destroy(); _silhouetteProgram.Destroy();
        }

    private:
        void createCube()
        {
            using namespace Render;
            using SilhouetteTutorial::Vertex;
            const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
            const std::array<glm::vec3, 6> tangents = {{{0,1,0}, {0,1,0}, {0,0,1}, {0,0,1}, {1,0,0}, {1,0,0}}};
            std::vector<Vertex> vertices;
            std::vector<glm::vec3> positions;
            std::vector<uint32_t> triangles;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n-u-v, n+u-v, n+u+v, n-u+v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (const auto& p : corners) { vertices.push_back({p, n}); positions.push_back(p); }
                triangles.insert(triangles.end(), {first, first+1, first+2, first, first+2, first+3});
            }
            const auto adjacency = Utils::BuildTriangleAdjacency(positions, triangles);
            _triangleIndexCount = static_cast<uint32_t>(triangles.size());
            _adjacencyIndexCount = static_cast<uint32_t>(adjacency.size());

            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _triangleBuffer.Create(); _triangleBuffer.Storage(Core::MakeData(triangles));
            _adjacencyBuffer.Create(); _adjacencyBuffer.Storage(Core::MakeData(adjacency));
            for (auto* vao : {&_surfaceVao, &_adjacencyVao})
            {
                vao->Create();
                vao->AttachVertices(0, _vertexBuffer, sizeof(Vertex));
                vao->Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
                vao->Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal)});
            }
            _surfaceVao.AttachIndices(_triangleBuffer);
            _adjacencyVao.AttachIndices(_adjacencyBuffer);
        }

        Camera _camera{glm::vec3(0, 0, 6), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Render::OpenGL::Buffer _vertexBuffer, _triangleBuffer, _adjacencyBuffer;
        Render::OpenGL::VertexArray _surfaceVao, _adjacencyVao;
        Render::OpenGL::ShaderProgram _surfaceProgram, _silhouetteProgram;
        uint32_t _triangleIndexCount{}, _adjacencyIndexCount{};
        glm::vec3 _lightPosition{3.0f, 2.5f, 0.0f};
        float _angle{0.5f}, _lightAngle{}, _lineWidth{1.0f};
        bool _animateLight{true}, _rotateObject{true}, _showSilhouette{true};
    };
}
