#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"
#include "SandboxCommon/Camera/InertialCamera.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevGLMCamera55App final : public RasterLesson
    {
      public:
        OGLDevGLMCamera55App(const char* title, int frames) : RasterLesson(title, frames) {}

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
        Pass<GridProgramParams> _gridProgram{{"GLMCamera_gridProgram.vert", "GLMCamera_gridProgram.frag"}};
        struct alignas(16) ObjectProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 objectColor{};
        };
        Pass<ObjectProgramParams> _objectProgram{
            {"GLMCamera_objectProgram.vert", "GLMCamera_objectProgram.frag"}};

      protected:
        Status prepareSample() override
        {
            _camera.Reset();
            return {};
        }

        void update(float deltaTime) override
        {
            if (!_cameraRecorder.playing())
                _camera.Update(getKeys(), getMouseButtons(), getXChange(), getYChange(), deltaTime);
            _lessonCamera = &_camera.Pose();
        }

        Status drawSample() override
        {

            clearColor(0.075f, 0.09f, 0.12f, 1.0f);
            EX_TRY(start());

            const auto projection = perspectiveNO(glm::radians(_settings.fieldOfView),
                                                  float(width()) / float(height()), 0.1f, 300.0f);
            const auto viewProjection = projection * _camera.Pose().View();

            select(_vertexArray);
            use(_objectProgram);
            _objectProgram.params.viewProjection = viewProjection;
            for (const auto& object : Sandbox::Scenes::GridLandmarks(0.5f))
            {
                _objectProgram.params.model = object.model;
                _objectProgram.params.objectColor = object.color;
                EX_TRY(vertices(36));
            }

            _gridProgram.program.blend = Blend::Alpha;
            _gridProgram.program.depthWrite = false;
            use(_gridProgram);
            _gridProgram.params.viewProjection = viewProjection;
            _gridProgram.params.cameraPosition = _camera.Pose().Position();
            _gridProgram.params.gridRadius = 80.0f;
            _gridProgram.params.cellSize = 0.5f;
            _gridProgram.params.minPixels = 5.0f;
            _gridProgram.params.showAxes = true;

            EX_TRY(vertices(6));

            end();
            return {};
        }

        Status drawGui() override
        {
            Sandbox::UI::DrawInertialCamera(_settings, _camera);
            return {};
        }

      private:
        Sandbox::InertialCamera _camera;
        Mesh _vertexArray;

        Sandbox::UI::InertialCameraSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
