#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"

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
            for (const auto& object : Sandbox::Scenes::GridLandmarks(0.0f))
            {
                _objectProgram.params.model = object.model;
                _objectProgram.params.objectColor = object.color;
                EX_TRY(vertices(36));
            }

            _gridProgram.program.blend = Blend::Alpha;
            _gridProgram.program.depthWrite = false;
            use(_gridProgram);
            _gridProgram.params.viewProjection = viewProjection;
            _gridProgram.params.cameraPosition = _camera.getCameraPosition();
            _gridProgram.params.gridRadius = _settings.gridRadius;
            _gridProgram.params.cellSize = _settings.cellSize;
            _gridProgram.params.minPixels = _settings.minPixels;
            _gridProgram.params.showAxes = _settings.showAxes;

            EX_TRY(vertices(6));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawEndlessGrid(_settings);
            return {};
        }

      private:
        Camera _camera{
            glm::vec3(5.0f, 4.0f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -122.0f, -22.0f, 4.0f, 0.12f};
        Mesh _vertexArray;

        Sandbox::UI::EndlessGridSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
