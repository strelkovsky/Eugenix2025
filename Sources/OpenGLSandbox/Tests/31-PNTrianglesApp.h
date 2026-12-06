#pragma once

#include <algorithm>
#include <array>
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
#include "TutorialSupport/TessellationProgram.h"
#include "TestUtils.h"

namespace Eugenix::PNTrianglesTutorial
{
    struct Vertex { glm::vec3 position; glm::vec3 normal; };

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
out vec3 normalVS;
void main() {
    gl_Position = vec4(position, 1.0);
    normalVS = normal;
}
)glsl";

    // The projected edge points and the center form a cubic Bezier triangle.
    inline constexpr std::string_view controlShader = R"glsl(
#version 460 core
layout(vertices = 3) out;
in vec3 normalVS[];
out vec3 normalTC[];
patch out vec3 b210, b120, b021, b012, b102, b201, b111;
uniform float tessLevel;

vec3 edgePoint(vec3 a, vec3 b, vec3 normal) {
    vec3 p = (2.0 * a + b) / 3.0;
    return p - dot(p - a, normalize(normal)) * normalize(normal);
}
void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    normalTC[gl_InvocationID] = normalVS[gl_InvocationID];
    if (gl_InvocationID == 0) {
        vec3 a = gl_in[0].gl_Position.xyz, b = gl_in[1].gl_Position.xyz, c = gl_in[2].gl_Position.xyz;
        b210 = edgePoint(a, b, normalVS[0]); b120 = edgePoint(b, a, normalVS[1]);
        b021 = edgePoint(b, c, normalVS[1]); b012 = edgePoint(c, b, normalVS[2]);
        b102 = edgePoint(c, a, normalVS[2]); b201 = edgePoint(a, c, normalVS[0]);
        vec3 edgeCenter = (b210 + b120 + b021 + b012 + b102 + b201) / 6.0;
        vec3 triangleCenter = (a + b + c) / 3.0;
        b111 = edgeCenter + (edgeCenter - triangleCenter) * 0.5;
        gl_TessLevelOuter[0] = tessLevel;
        gl_TessLevelOuter[1] = tessLevel;
        gl_TessLevelOuter[2] = tessLevel;
        gl_TessLevelInner[0] = tessLevel;
    }
}
)glsl";

    inline constexpr std::string_view evaluationShader = R"glsl(
#version 460 core
layout(triangles, equal_spacing, ccw) in;
in vec3 normalTC[];
patch in vec3 b210, b120, b021, b012, b102, b201, b111;
uniform mat4 world;
uniform mat4 viewProjection;
uniform int pnEnabled;
out vec3 worldPosition;
out vec3 worldNormal;
void main() {
    float u = gl_TessCoord.x, v = gl_TessCoord.y, w = gl_TessCoord.z;
    vec3 a = gl_in[0].gl_Position.xyz, b = gl_in[1].gl_Position.xyz, c = gl_in[2].gl_Position.xyz;
    vec3 p = a*u + b*v + c*w;
    if (pnEnabled != 0) {
        p = a*u*u*u + b*v*v*v + c*w*w*w
          + 3.0 * (b210*u*u*v + b120*u*v*v + b021*v*v*w
                 + b012*v*w*w + b102*u*w*w + b201*u*u*w)
          + 6.0 * b111*u*v*w;
    }
    vec3 n = normalize(normalTC[0]*u + normalTC[1]*v + normalTC[2]*w);
    vec4 worldPoint = world * vec4(p, 1.0);
    worldPosition = worldPoint.xyz;
    worldNormal = transpose(inverse(mat3(world))) * n;
    gl_Position = viewProjection * worldPoint;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 objectColor;
uniform int wireframePass;
out vec4 color;
void main() {
    if (wireframePass != 0) { color = vec4(0.025, 0.03, 0.04, 1.0); return; }
    vec3 light = normalize(vec3(2.0, 4.0, 6.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    color = vec4(objectColor * (0.25 + 0.75 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevPNTrianglesApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            GLint patchVertices = 0, maxLevel = 0;
            glGetIntegerv(GL_MAX_PATCH_VERTICES, &patchVertices);
            glGetIntegerv(GL_MAX_TESS_GEN_LEVEL, &maxLevel);
            if (patchVertices < 3 || maxLevel < 1)
                throw std::runtime_error("This OpenGL context does not support tessellation patches");
            _maxTessLevel = static_cast<float>(std::min(maxLevel, 32));
            _tessLevel = std::min(_tessLevel, _maxTessLevel);
            Tutorial::BuildTessellationProgram(_program, PNTrianglesTutorial::vertexShader,
                PNTrianglesTutorial::controlShader, PNTrianglesTutorial::evaluationShader,
                PNTrianglesTutorial::fragmentShader);
            createIcosahedron();
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glClearColor(0.08f, 0.11f, 0.16f, 1.0f);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate) _angle += deltaTime * 0.35f;
        }

        void onRender() override
        {
            using namespace Render;
            OpenGL::Commands::Viewport(0, 0, width(), height());
            OpenGL::Commands::Clear(ClearFlags::Color | ClearFlags::Depth);
            const auto viewProjection = glm::perspective(glm::radians(45.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _vao.Bind();
            OpenGL::Commands::PatchVertices(3);

            drawModel(glm::vec3(-1.5f, 0, 0), false, 1.0f, glm::vec3(0.35f, 0.55f, 0.78f));
            drawModel(glm::vec3(1.5f, 0, 0), _pnEnabled, _tessLevel, glm::vec3(0.85f, 0.57f, 0.26f));
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(385, 175), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 31: PN Triangles");
            ImGui::TextUnformatted("Left: original mesh. Right: tessellated mesh.");
            ImGui::SetNextItemWidth(200.0f);
            ImGui::SliderFloat("Tessellation level", &_tessLevel, 1.0f, _maxTessLevel, "%.0f");
            ImGui::Checkbox("PN curved surface", &_pnEnabled);
            ImGui::Checkbox("Show generated triangles", &_wireframe);
            ImGui::Checkbox("Rotate models", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look. Z: wireframe.");
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (key == GLFW_KEY_Z && action == GLFW_PRESS) _wireframe = !_wireframe;
        }

        void onCleanup() override
        {
            _vao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _program.Destroy();
        }

    private:
        void drawModel(const glm::vec3& position, bool curved, float level, const glm::vec3& color)
        {
            using namespace Render;
            const auto world = glm::translate(glm::mat4(1.0f), position) *
                glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));
            _program.SetUniform("world", world);
            _program.SetUniform("tessLevel", level);
            _program.SetUniform("pnEnabled", curved ? 1 : 0);
            _program.SetUniform("objectColor", color);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            _program.SetUniform("wireframePass", 0);
            OpenGL::Commands::DrawIndexed(PrimitiveType::Patches, _indexCount, DataType::UInt);
            glDisable(GL_POLYGON_OFFSET_FILL);
            if (_wireframe)
            {
                glDepthFunc(GL_LEQUAL);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                _program.SetUniform("wireframePass", 1);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Patches, _indexCount, DataType::UInt);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                glDepthFunc(GL_LESS);
            }
        }

        void createIcosahedron()
        {
            using namespace Render;
            using PNTrianglesTutorial::Vertex;
            constexpr float phi = 1.61803398875f;
            const std::array<glm::vec3, 12> points = {{{-1,phi,0}, {1,phi,0}, {-1,-phi,0}, {1,-phi,0},
                {0,-1,phi}, {0,1,phi}, {0,-1,-phi}, {0,1,-phi}, {phi,0,-1}, {phi,0,1}, {-phi,0,-1}, {-phi,0,1}}};
            const std::vector<uint32_t> indices = {0,11,5, 0,5,1, 0,1,7, 0,7,10, 0,10,11,
                1,5,9, 5,11,4, 11,10,2, 10,7,6, 7,1,8, 3,9,4, 3,4,2, 3,2,6, 3,6,8, 3,8,9,
                4,9,5, 2,4,11, 6,2,10, 8,6,7, 9,8,1};
            std::vector<Vertex> vertices;
            vertices.reserve(points.size());
            for (const auto& point : points)
            {
                const auto normal = glm::normalize(point);
                vertices.push_back({normal * 1.2f, normal});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _indexBuffer.Create(); _indexBuffer.Storage(Core::MakeData(indices));
            _vao.Create(); _vao.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _vao.AttachIndices(_indexBuffer);
            _vao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
            _vao.Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal)});
        }

        Camera _camera{glm::vec3(0, 0, 8), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer;
        Render::OpenGL::VertexArray _vao;
        Render::OpenGL::ShaderProgram _program;
        uint32_t _indexCount{};
        float _tessLevel{8.0f}, _maxTessLevel{32.0f}, _angle{0.25f};
        bool _pnEnabled{true}, _wireframe{true}, _rotate{true};
    };
}
