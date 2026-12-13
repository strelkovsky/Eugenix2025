#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace VertexPullingTutorial
    {
        struct alignas(16) Vertex
        {
            glm::vec4 position, color;
        };
    } // namespace VertexPullingTutorial
    class OGLDevVertexPulling53App final : public RasterLesson
    {
      public:
        OGLDevVertexPulling53App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) AttributeProgramParams
        {
            alignas(16) glm::mat4 transform{};
            alignas(16) int selectedVertex{};
        };
        Pass<AttributeProgramParams> _attributeProgram{
            {"VertexPulling_attributeProgram.vert", "VertexPulling_attributeProgram.frag"}};
        struct alignas(16) PullingProgramParams
        {
            alignas(16) glm::mat4 transform{};
            alignas(16) int selectedVertex{};
        };
        Pass<PullingProgramParams> _pullingProgram{
            {"VertexPulling_pullingProgram.vert", "VertexPulling_pullingProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            using VertexPullingTutorial::Vertex;

            const std::array<Vertex, 4> vertices = {
                {{{-1.0f, -1.0f, 0.0f, 1.0f}, {0.95f, 0.20f, 0.20f, 1.0f}},
                 {{1.0f, -1.0f, 0.0f, 1.0f}, {0.20f, 0.85f, 0.30f, 1.0f}},
                 {{1.0f, 1.0f, 0.0f, 1.0f}, {0.20f, 0.45f, 1.00f, 1.0f}},
                 {{-1.0f, 1.0f, 0.0f, 1.0f}, {1.00f, 0.70f, 0.15f, 1.0f}}}};
            const std::array<uint32_t, 6> indices = {0, 1, 2, 0, 2, 3};

            EX_ASSIGN(_vertexBuffer, storage(sizeof(vertices), vertices.data()));

            EX_ASSIGN(_indexBuffer, storage(sizeof(indices), indices.data()));

            EX_TRY(_attributeArray.vertices(0, _vertexBuffer, sizeof(Vertex)));
            _attributeArray.indices = _indexBuffer;
            _attributeArray.attribute(0, 4, offsetof(Vertex, position));
            _attributeArray.attribute(1, 4, offsetof(Vertex, color));

            _pullingArray.indices = _indexBuffer;
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());

            if (_rotate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        Result<> drawSample() override
        {

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            EX_TRY(drawPanel(_attributeProgram, _attributeArray, viewProjection, -1.45f));
            bindings.vertices = _vertexBuffer;
            EX_TRY(drawPanel(_pullingProgram, _pullingArray, viewProjection, 1.45f));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 160.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 53: Vertex Pulling");
            ImGui::TextUnformatted("Left: vertex attributes. Right: SSBO pulling.");
            ImGui::TextUnformatted("Both use the same vertex and index buffers.");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderInt("Vertex ID (-1: none)", &_selectedVertex, -1, 3);
            ImGui::Checkbox("Rotate", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawPanel(auto& program, Mesh& vertexArray, const glm::mat4& viewProjection, float x)
        {

            const auto model = glm::translate(glm::mat4(1.0f), glm::vec3(x, 0.0f, 0.0f)) *
                               glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0.0f, 1.0f, 0.0f));
            use(program);
            program.params.transform = viewProjection * model;
            program.params.selectedVertex = _selectedVertex;
            select(vertexArray);
            EX_TRY(indexed(6));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer* _vertexBuffer{};
        Buffer* _indexBuffer{};
        Mesh _attributeArray;
        Mesh _pullingArray;

        float _angle{};
        int _selectedVertex{-1};
        bool _rotate{};
    };
} // namespace Eugenix::Vulkan::Tutorial
