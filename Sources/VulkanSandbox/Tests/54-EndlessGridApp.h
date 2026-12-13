#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevEndlessGrid54App final : public RasterLesson
    {
      public:
        OGLDevEndlessGrid54App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GridProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float gridRadius{};
            alignas(16) float cellSize{};
            alignas(16) float minPixels{};
            alignas(16) int showAxes{};
        };
        Pass<GridProgramParams> _gridProgram{
            {"EndlessGrid_gridProgram.vert", "EndlessGrid_gridProgram.frag"}};
        struct alignas(16) ObjectProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 objectColor{};
        };
        Pass<ObjectProgramParams> _objectProgram{
            {"EndlessGrid_objectProgram.vert", "EndlessGrid_objectProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.075f, 0.09f, 0.12f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 300.0f) *
                _camera.CalculateViewMatrix();

            select(_vertexArray);
            use(_objectProgram);
            _objectProgram.params.viewProjection = viewProjection;
            EX_TRY(drawObject(glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.90f, 0.50f, 0.22f)));
            EX_TRY(drawObject(glm::vec3(2.0f, 0.0f, -2.0f), glm::vec3(0.25f, 0.65f, 0.85f)));
            EX_TRY(drawObject(glm::vec3(-2.0f, 0.5f, -3.0f), glm::vec3(0.48f, 0.75f, 0.34f)));

            _gridProgram.program.blend = Blend::Alpha;
            _gridProgram.program.depthWrite = false;
            use(_gridProgram);
            _gridProgram.params.viewProjection = viewProjection;
            _gridProgram.params.cameraPosition = _camera.getCameraPosition();
            _gridProgram.params.gridRadius = _gridRadius;
            _gridProgram.params.cellSize = _cellSize;
            _gridProgram.params.minPixels = _minPixels;
            _gridProgram.params.showAxes = _showAxes;

            EX_TRY(vertices(6));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(370.0f, 175.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 54: Endless Grid");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Cell size", &_cellSize, 0.05f, 2.0f, "%.2f");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Grid radius", &_gridRadius, 20.0f, 150.0f, "%.0f");
            ImGui::SetNextItemWidth(170.0f);
            ImGui::SliderFloat("Minimum pixels", &_minPixels, 2.0f, 20.0f, "%.1f");
            ImGui::Checkbox("Show world axes", &_showAxes);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(const glm::vec3& position, const glm::vec3& color)
        {
            const auto model = glm::translate(glm::mat4(1.0f), position);
            _objectProgram.params.model = model;
            _objectProgram.params.objectColor = color;
            EX_TRY(vertices(36));
            return {};
        }

        Camera _camera{
            glm::vec3(5.0f, 4.0f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -122.0f, -22.0f, 4.0f, 0.12f};
        Mesh _vertexArray;

        float _cellSize{0.25f};
        float _gridRadius{80.0f};
        float _minPixels{5.0f};
        bool _showAxes{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
