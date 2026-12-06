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

namespace Eugenix::LearnSceneGraph
{
    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 model;
uniform mat4 viewProjection;
out vec3 localPosition;
void main()
{
    localPosition = position;
    gl_Position = viewProjection * model * vec4(position, 1.0);
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 localPosition;
uniform vec3 tint;
out vec4 color;
void main()
{
    float shade = 0.65 + 0.35 * (localPosition.y * 0.5 + 0.5);
    color = vec4(tint * shade, 1.0);
}
)glsl";

    struct Node
    {
        glm::mat4 local{ 1.0f };
        glm::vec3 color{ 1.0f };
        bool renderable{};
        std::vector<Node> children;
    };

    inline std::array<glm::vec4, 6> extractPlanes(const glm::mat4& matrix)
    {
        const auto rows = glm::transpose(matrix);
        std::array<glm::vec4, 6> planes =
        {{
            rows[3] + rows[0], rows[3] - rows[0],
            rows[3] + rows[1], rows[3] - rows[1],
            rows[3] + rows[2], rows[3] - rows[2]
        }};
        for (auto& plane : planes)
        {
            plane /= glm::length(glm::vec3(plane));
        }
        return planes;
    }

    inline bool sphereVisible(const std::array<glm::vec4, 6>& planes, const glm::vec3& center, float radius)
    {
        for (const auto& plane : planes)
        {
            if (glm::dot(glm::vec3(plane), center) + plane.w < -radius) return false;
        }
        return true;
    }
}

namespace Eugenix
{
    class LearnOpenGLSceneGraphApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnSceneGraph::vertex, LearnSceneGraph::fragment);
            createCube();
            createScene();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate) _angle += deltaTime * 0.45f;
        }

        void onRender() override
        {
            if (width() <= 0 || height() <= 0) return;
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 90.0f
            ) * _camera.CalculateViewMatrix();
            _planes = LearnSceneGraph::extractPlanes(viewProjection);
            _visible = 0;
            _tested = 0;
            _root.children.back().local = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _array.Bind();
            drawNode(_root, glm::mat4(1.0f));
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 180), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Scene Graph and Culling");
            ImGui::Checkbox("Frustum culling", &_culling);
            ImGui::Checkbox("Animate parent", &_animate);
            ImGui::Text("Drawn: %d / %d", _visible, _tested);
            ImGui::TextUnformatted("Orange and blue cubes inherit parent rotation.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _array.Destroy();
            _vertices.Destroy();
            _program.Destroy();
        }

    private:
        void drawNode(const LearnSceneGraph::Node& node, const glm::mat4& parent)
        {
            const auto world = parent * node.local;
            if (node.renderable)
            {
                ++_tested;
                const glm::vec3 center(world[3]);
                const float scale = std::max({
                    glm::length(glm::vec3(world[0])),
                    glm::length(glm::vec3(world[1])),
                    glm::length(glm::vec3(world[2]))
                });
                const bool visible = !_culling || LearnSceneGraph::sphereVisible(_planes, center, 1.732051f * scale);
                if (visible)
                {
                    ++_visible;
                    _program.SetUniform("model", world);
                    _program.SetUniform("tint", node.color);
                    Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 36);
                }
            }
            // A hidden parent mesh does not imply its children are outside the frustum.
            for (const auto& child : node.children) drawNode(child, world);
        }

        void createScene()
        {
            for (int z = -10; z <= 10; ++z)
            {
                for (int x = -10; x <= 10; ++x)
                {
                    LearnSceneGraph::Node node;
                    node.local = glm::translate(glm::mat4(1), glm::vec3(x * 3.0f, -1.0f, z * 3.0f));
                    node.local = glm::scale(node.local, glm::vec3(0.45f));
                    node.color = { 0.16f + float((x + 10) % 4) * 0.07f, 0.45f, 0.65f };
                    node.renderable = true;
                    _root.children.push_back(node);
                }
            }
            LearnSceneGraph::Node parent;
            LearnSceneGraph::Node child;
            child.local = glm::translate(glm::mat4(1), glm::vec3(4, 2, 0));
            child.color = { 1.0f, 0.35f, 0.08f };
            child.renderable = true;
            LearnSceneGraph::Node grandchild;
            grandchild.local = glm::translate(glm::mat4(1), glm::vec3(2, 1.5f, 0));
            grandchild.local = glm::scale(grandchild.local, glm::vec3(0.45f));
            grandchild.color = { 0.1f, 0.75f, 1.0f };
            grandchild.renderable = true;
            child.children.push_back(grandchild);
            parent.children.push_back(child);
            _root.children.push_back(parent);
        }

        void createCube()
        {
            const std::array<glm::vec3, 8> p =
            {{
                { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
                { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 }
            }};
            const std::array<int, 36> indices =
            {{
                0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6,
                0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7,
                0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2
            }};
            std::vector<glm::vec3> vertices;
            for (int index : indices) vertices.push_back(p[index]);
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(glm::vec3));
            _array.Attribute({ 0, 3, Render::DataType::Float, false, 0 });
        }

        Camera _camera { glm::vec3(0, 10, 22), glm::vec3(0, 1, 0), -90.0f, -20.0f, 8.0f, 0.12f };
        LearnSceneGraph::Node _root;
        std::array<glm::vec4, 6> _planes{};
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        float _angle{};
        int _visible{};
        int _tested{};
        bool _culling{ true };
        bool _animate{ true };
    };
}
