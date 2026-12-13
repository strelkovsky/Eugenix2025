#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace PNTrianglesTutorial
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace PNTrianglesTutorial

    class OGLDevPNTrianglesApp final : public RasterLesson
    {
      public:
        OGLDevPNTrianglesApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.tessellationShader = true;
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) float tessLevel{};
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int pnEnabled{};
            alignas(16) glm::vec3 objectColor{};
            alignas(16) int wireframePass{};
        };
        Pass<ProgramParams> _program{{"PNTriangles.vert", "PNTriangles.frag", "", "PNTriangles"}};

      protected:
        Result<> prepareSample() override
        {

            int patchVertices = 0, maxLevel = 0;
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            patchVertices = int(props.limits.maxTessellationPatchSize);
            maxLevel = int(props.limits.maxTessellationGenerationLevel);
            if (patchVertices < 3 || maxLevel < 1)
                return fail(ErrorKind::Unsupported, "This device does not support tessellation patches");
            _maxTessLevel = static_cast<float>(std::min(maxLevel, 32));
            _tessLevel = std::min(_tessLevel, _maxTessLevel);

            EX_TRY(createIcosahedron());

            clearColor(0.08f, 0.11f, 0.16f, 1.0f);
            return {};
        }

        void update(float deltaTime) override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
                    _wireframe = !_wireframe;
            }
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
                _angle += deltaTime * 0.35f;
        }

        Result<> drawSample() override
        {

            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_program);
            _program.params.viewProjection = viewProjection;
            select(_vao);

            EX_TRY(drawModel(glm::vec3(-1.5f, 0, 0), false, 1.0f, glm::vec3(0.35f, 0.55f, 0.78f)));
            EX_TRY(drawModel(glm::vec3(1.5f, 0, 0), _pnEnabled, _tessLevel, glm::vec3(0.85f, 0.57f, 0.26f)));

            end();
            return {};
        }

        Result<> drawGui() override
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
            return {};
        }

      private:
        Result<> drawModel(const glm::vec3& position, bool curved, float level, const glm::vec3& color)
        {

            const auto world = glm::translate(glm::mat4(1.0f), position) *
                               glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));
            _program.params.world = world;
            _program.params.tessLevel = level;
            _program.params.pnEnabled = curved ? 1 : 0;
            _program.params.objectColor = color;
            _program.program.bias = true;

            _program.params.wireframePass = 0;
            EX_TRY(indexed(_indexCount));
            _program.program.bias = false;
            if (_wireframe)
            {

                _program.program.wire = true;
                _program.params.wireframePass = 1;
                EX_TRY(indexed(_indexCount));
                _program.program.wire = false;
            }
            return {};
        }

        Result<> createIcosahedron()
        {

            using PNTrianglesTutorial::Vertex;
            constexpr float phi = 1.61803398875f;
            const std::array<glm::vec3, 12> points = {{{-1, phi, 0},
                                                       {1, phi, 0},
                                                       {-1, -phi, 0},
                                                       {1, -phi, 0},
                                                       {0, -1, phi},
                                                       {0, 1, phi},
                                                       {0, -1, -phi},
                                                       {0, 1, -phi},
                                                       {phi, 0, -1},
                                                       {phi, 0, 1},
                                                       {-phi, 0, -1},
                                                       {-phi, 0, 1}}};
            const std::vector<uint32_t> indices = {0, 11, 5, 0, 5,  1,  0,  1,  7,  0,  7, 10, 0, 10, 11,
                                                   1, 5,  9, 5, 11, 4,  11, 10, 2,  10, 7, 6,  7, 1,  8,
                                                   3, 9,  4, 3, 4,  2,  3,  2,  6,  3,  6, 8,  3, 8,  9,
                                                   4, 9,  5, 2, 4,  11, 6,  2,  10, 8,  6, 7,  9, 8,  1};
            std::vector<Vertex> vertices;
            vertices.reserve(points.size());
            for (const auto& point : points)
            {
                const auto normal = glm::normalize(point);
                vertices.push_back({normal * 1.2f, normal});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_indexBuffer, upload(indices));
            EX_TRY(_vao.vertices(0, _vertexBuffer, sizeof(Vertex)));
            _vao.indices = _indexBuffer;
            _vao.attribute(0, 3, offsetof(Vertex, position));
            _vao.attribute(1, 3, offsetof(Vertex, normal));
            return {};
        }

        Camera _camera{glm::vec3(0, 0, 8), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _vao;

        uint32_t _indexCount{};
        float _tessLevel{8.0f}, _maxTessLevel{32.0f}, _angle{0.25f};
        bool _pnEnabled{true}, _wireframe{true}, _rotate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
