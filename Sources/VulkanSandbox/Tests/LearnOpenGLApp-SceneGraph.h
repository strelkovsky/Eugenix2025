#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnSceneGraphData
    {
        struct Node
        {
            glm::mat4 local{1.0f};
            glm::vec3 color{1.0f};
            bool renderable{};
            std::vector<Node> children;
        };
        inline std::array<glm::vec4, 6> extractPlanes(const glm::mat4& matrix)
        {
            const auto rows = glm::transpose(matrix);
            std::array<glm::vec4, 6> planes = {{rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1],
                                                rows[3] - rows[1], rows[3] + rows[2], rows[3] - rows[2]}};
            for (auto& plane : planes)
            {
                plane /= glm::length(glm::vec3(plane));
            }
            return planes;
        }

        inline bool sphereVisible(const std::array<glm::vec4, 6>& planes, const glm::vec3& center,
                                  float radius)
        {
            for (const auto& plane : planes)
            {
                if (glm::dot(glm::vec3(plane), center) + plane.w < -radius)
                    return false;
            }
            return true;
        }
    } // namespace LearnSceneGraphData

    class LearnOpenGLSceneGraphApp final : public RasterLesson
    {
      public:
        LearnOpenGLSceneGraphApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<ProgramParams> _program{{"SceneGraph.vert", "SceneGraph.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createCube());
            createScene();
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
                _angle += deltaTime * 0.45f;
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 90.0f) *
                _camera.CalculateViewMatrix();
            _planes = LearnSceneGraphData::extractPlanes(viewProjection);
            _visible = 0;
            _tested = 0;
            _root.children.back().local = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            select(_array);
            EX_TRY(drawNode(_root, glm::mat4(1.0f)));

            end();
            return {};
        }

        Result<> drawGui() override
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
            return {};
        }

      private:
        Result<> drawNode(const LearnSceneGraphData::Node& node, const glm::mat4& parent)
        {
            const auto world = parent * node.local;
            if (node.renderable)
            {
                ++_tested;
                const glm::vec3 center(world[3]);
                const float scale =
                    std::max({glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])),
                              glm::length(glm::vec3(world[2]))});
                const bool visible =
                    !_culling || LearnSceneGraphData::sphereVisible(_planes, center, 1.732051f * scale);
                if (visible)
                {
                    ++_visible;
                    _program.params.model = world;
                    _program.params.tint = node.color;
                    EX_TRY(vertices(36));
                }
            }

            for (const auto& child : node.children)
                EX_TRY(drawNode(child, world));
            return {};
        }

        void createScene()
        {
            for (int z = -10; z <= 10; ++z)
            {
                for (int x = -10; x <= 10; ++x)
                {
                    LearnSceneGraphData::Node node;
                    node.local = glm::translate(glm::mat4(1), glm::vec3(x * 3.0f, -1.0f, z * 3.0f));
                    node.local = glm::scale(node.local, glm::vec3(0.45f));
                    node.color = {0.16f + float((x + 10) % 4) * 0.07f, 0.45f, 0.65f};
                    node.renderable = true;
                    _root.children.push_back(node);
                }
            }
            LearnSceneGraphData::Node parent;
            LearnSceneGraphData::Node child;
            child.local = glm::translate(glm::mat4(1), glm::vec3(4, 2, 0));
            child.color = {1.0f, 0.35f, 0.08f};
            child.renderable = true;
            LearnSceneGraphData::Node grandchild;
            grandchild.local = glm::translate(glm::mat4(1), glm::vec3(2, 1.5f, 0));
            grandchild.local = glm::scale(grandchild.local, glm::vec3(0.45f));
            grandchild.color = {0.1f, 0.75f, 1.0f};
            grandchild.renderable = true;
            child.children.push_back(grandchild);
            parent.children.push_back(child);
            _root.children.push_back(parent);
        }

        Result<> createCube()
        {
            const std::array<glm::vec3, 8> p = {{{-1, -1, -1},
                                                 {1, -1, -1},
                                                 {1, 1, -1},
                                                 {-1, 1, -1},
                                                 {-1, -1, 1},
                                                 {1, -1, 1},
                                                 {1, 1, 1},
                                                 {-1, 1, 1}}};
            const std::array<int, 36> indices = {{0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                                                  3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2}};
            std::vector<glm::vec3> vertices;
            for (int index : indices)
                vertices.push_back(p[index]);

            EX_ASSIGN(_vertices, upload(vertices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(glm::vec3)));
            _array.attribute(0, 3, 0);
            return {};
        }

        Camera _camera{glm::vec3(0, 10, 22), glm::vec3(0, 1, 0), -90.0f, -20.0f, 8.0f, 0.12f};
        LearnSceneGraphData::Node _root;
        std::array<glm::vec4, 6> _planes{};
        Buffer* _vertices{};
        Mesh _array;

        float _angle{};
        int _visible{};
        int _tested{};
        bool _culling{true};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
