#pragma once

#include "TutorialSupport/GeometryProgram.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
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

namespace Eugenix::LearnGeometryShader
{
    struct PointVertex
    {
        glm::vec2 position;
        glm::vec3 color;
    };

    struct MeshVertex
    {
        glm::vec3 position;
        glm::vec3 normal;
    };

    inline constexpr std::string_view pointVertex = R"glsl(
#version 460 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
out PointData
{
    vec3 color;
} pointOut;

void main()
{
    gl_Position = vec4(position, 0.0, 1.0);
    pointOut.color = color;
}
)glsl";

    inline constexpr std::string_view houseGeometry = R"glsl(
#version 460 core
layout(points) in;
layout(triangle_strip, max_vertices = 5) out;
in PointData
{
    vec3 color;
} pointIn[];
out vec3 fragmentColor;
uniform float houseSize;
uniform float aspectCorrection;

void emitHouseVertex(vec2 offset, vec3 color)
{
    fragmentColor = color;
    gl_Position = gl_in[0].gl_Position + vec4(offset * vec2(aspectCorrection, 1.0) * houseSize, 0.0, 0.0);
    EmitVertex();
}

void main()
{
    emitHouseVertex(vec2(-1.0, -1.0), pointIn[0].color);
    emitHouseVertex(vec2( 1.0, -1.0), pointIn[0].color);
    emitHouseVertex(vec2(-1.0,  0.3), pointIn[0].color);
    emitHouseVertex(vec2( 1.0,  0.3), pointIn[0].color);
    emitHouseVertex(vec2( 0.0,  1.0), vec3(1.0));
    EndPrimitive();
}
)glsl";

    inline constexpr std::string_view colorFragment = R"glsl(
#version 460 core
in vec3 fragmentColor;
out vec4 color;

void main()
{
    color = vec4(fragmentColor, 1.0);
}
)glsl";

    inline constexpr std::string_view meshVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
out VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexOut;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    vertexOut.worldPosition = world.xyz;
    vertexOut.worldNormal = normalize(transpose(inverse(mat3(model))) * normal);
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view explodeGeometry = R"glsl(
#version 460 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
in VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexIn[];
out vec3 fragmentColor;
uniform mat4 viewProjection;
uniform float displacement;

void main()
{
    vec3 edgeA = vertexIn[1].worldPosition - vertexIn[0].worldPosition;
    vec3 edgeB = vertexIn[2].worldPosition - vertexIn[0].worldPosition;
    vec3 faceNormal = normalize(cross(edgeA, edgeB));
    float diffuse = max(dot(faceNormal, normalize(vec3(0.5, 1.0, 1.0))), 0.0);
    for (int i = 0; i < 3; ++i)
    {
        vec3 world = vertexIn[i].worldPosition + faceNormal * displacement;
        fragmentColor = vec3(0.18, 0.52, 0.90) * (0.25 + 0.75 * diffuse);
        gl_Position = viewProjection * vec4(world, 1.0);
        EmitVertex();
    }
    EndPrimitive();
}
)glsl";

    inline constexpr std::string_view normalGeometry = R"glsl(
#version 460 core
layout(triangles) in;
layout(line_strip, max_vertices = 6) out;
in VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexIn[];
out vec3 fragmentColor;
uniform mat4 viewProjection;
uniform float normalLength;

void main()
{
    for (int i = 0; i < 3; ++i)
    {
        vec3 n = normalize(vertexIn[i].worldNormal);
        vec3 start = vertexIn[i].worldPosition + n * 0.005;
        fragmentColor = vec3(1.0, 0.3, 0.05);
        gl_Position = viewProjection * vec4(start, 1.0);
        EmitVertex();
        fragmentColor = vec3(1.0, 0.9, 0.15);
        gl_Position = viewProjection * vec4(start + n * normalLength, 1.0);
        EmitVertex();
        EndPrimitive();
    }
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLGeometryShaderApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace LearnGeometryShader;
            Tutorial::BuildGeometryProgram(_houseProgram, pointVertex, houseGeometry, colorFragment);
            Tutorial::BuildGeometryProgram(_meshProgram, meshVertex, explodeGeometry, colorFragment);
            Tutorial::BuildGeometryProgram(_normalProgram, meshVertex, normalGeometry, colorFragment);
            createPoints();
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
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glClearColor(0.04f, 0.055f, 0.085f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            if (_mode == 0)
            {
                glDisable(GL_DEPTH_TEST);
                _houseProgram.Bind();
                _houseProgram.SetUniform("houseSize", _houseSize);
                _houseProgram.SetUniform("aspectCorrection", float(height()) / float(width()));
                _pointsArray.Bind();
                glDrawArrays(GL_POINTS, 0, 4);
                glEnable(GL_DEPTH_TEST);
                return;
            }

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();
            auto model = glm::rotate(glm::mat4(1.0f), glm::radians(22.0f), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(-12.0f), glm::vec3(1, 0, 0));
            const float displacement = _mode == 1
                ? _explosion * (_animate ? 0.5f + 0.5f * std::sin(_time) : 1.0f)
                : 0.0f;
            _meshProgram.Bind();
            _meshProgram.SetUniform("model", model);
            _meshProgram.SetUniform("viewProjection", viewProjection);
            _meshProgram.SetUniform("displacement", displacement);
            _meshArray.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, _vertexCount);

            if (_mode == 2)
            {
                glDepthFunc(GL_LEQUAL);
                _normalProgram.Bind();
                _normalProgram.SetUniform("model", model);
                _normalProgram.SetUniform("viewProjection", viewProjection);
                _normalProgram.SetUniform("normalLength", _normalLength);
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, _vertexCount);
                glDepthFunc(GL_LESS);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Geometry Shader");
            const char* modes[] = { "Points to houses", "Exploding triangles", "Vertex normals" };
            ImGui::Combo("Exercise", &_mode, modes, IM_ARRAYSIZE(modes));
            if (_mode == 0)
            {
                ImGui::SliderFloat("House size", &_houseSize, 0.08f, 0.35f);
                ImGui::TextUnformatted("4 points -> 4 triangle strips, 5 vertices each.");
            }
            else if (_mode == 1)
            {
                ImGui::SliderFloat("Displacement", &_explosion, 0.0f, 2.0f);
                ImGui::Checkbox("Animate", &_animate);
                ImGui::TextUnformatted("Each triangle moves along its face normal.");
            }
            else
            {
                ImGui::SliderFloat("Normal length", &_normalLength, 0.1f, 1.5f);
                ImGui::TextUnformatted("Orange lines: normals at triangle vertices.");
                ImGui::TextUnformatted("Shared corners are repeated for each face.");
            }
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look (3D).");
            ImGui::End();
        }

        void onCleanup() override
        {
            _pointsArray.Destroy();
            _pointsBuffer.Destroy();
            _meshArray.Destroy();
            _meshBuffer.Destroy();
            _houseProgram.Destroy();
            _meshProgram.Destroy();
            _normalProgram.Destroy();
        }

    private:
        void createPoints()
        {
            using namespace Render;
            using LearnGeometryShader::PointVertex;
            const std::array<PointVertex, 4> points =
            {{
                { { -0.5f, -0.5f }, { 1.0f, 0.25f, 0.15f } },
                { {  0.5f, -0.5f }, { 0.20f, 0.85f, 0.30f } },
                { {  0.5f,  0.5f }, { 0.25f, 0.45f, 1.0f } },
                { { -0.5f,  0.5f }, { 0.95f, 0.65f, 0.15f } }
            }};
            _pointsBuffer.Create();
            _pointsBuffer.Storage({ points.data(), sizeof(points) });
            _pointsArray.Create();
            _pointsArray.AttachVertices(0, _pointsBuffer, sizeof(PointVertex));
            _pointsArray.Attribute({ 0, 2, DataType::Float, false, offsetof(PointVertex, position) });
            _pointsArray.Attribute({ 1, 3, DataType::Float, false, offsetof(PointVertex, color) });
        }

        void createMesh()
        {
            using namespace Render;
            using LearnGeometryShader::MeshVertex;
            const std::array<glm::vec3, 6> positions =
            {{
                { 0.0f, 1.5f, 0.0f }, { 0.0f, -1.5f, 0.0f },
                { 1.2f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.2f },
                { -1.2f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.2f }
            }};
            const std::array<std::array<int, 3>, 8> faces =
            {{
                {{ 0, 2, 3 }}, {{ 0, 3, 4 }}, {{ 0, 4, 5 }}, {{ 0, 5, 2 }},
                {{ 1, 3, 2 }}, {{ 1, 4, 3 }}, {{ 1, 5, 4 }}, {{ 1, 2, 5 }}
            }};
            std::vector<MeshVertex> vertices;
            for (const auto& face : faces)
            {
                glm::vec3 a = positions[face[0]];
                glm::vec3 b = positions[face[1]];
                glm::vec3 c = positions[face[2]];
                glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
                if (glm::dot(normal, a + b + c) < 0.0f)
                {
                    std::swap(b, c);
                    normal = -normal;
                }
                vertices.push_back({ a, normal });
                vertices.push_back({ b, normal });
                vertices.push_back({ c, normal });
            }
            _vertexCount = static_cast<uint32_t>(vertices.size());
            _meshBuffer.Create();
            _meshBuffer.Storage(Core::MakeData(vertices));
            _meshArray.Create();
            _meshArray.AttachVertices(0, _meshBuffer, sizeof(MeshVertex));
            _meshArray.Attribute({ 0, 3, DataType::Float, false, offsetof(MeshVertex, position) });
            _meshArray.Attribute({ 1, 3, DataType::Float, false, offsetof(MeshVertex, normal) });
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 6.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::Buffer _pointsBuffer;
        Render::OpenGL::Buffer _meshBuffer;
        Render::OpenGL::VertexArray _pointsArray;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::ShaderProgram _houseProgram;
        Render::OpenGL::ShaderProgram _meshProgram;
        Render::OpenGL::ShaderProgram _normalProgram;
        uint32_t _vertexCount{};
        float _houseSize{ 0.22f };
        float _explosion{ 1.0f };
        float _normalLength{ 0.6f };
        float _time{};
        int _mode{};
        bool _animate{ true };
    };
}
