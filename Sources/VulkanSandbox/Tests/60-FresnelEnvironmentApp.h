#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Materials.h"
#include "SandboxCommon/Imaging/Environment.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevFresnel60App final : public RasterLesson
    {
      public:
        OGLDevFresnel60App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _backgroundProgram.program.useDepth = false;
        }

      private:
        struct alignas(16) BackgroundProgramParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
        };
        Pass<BackgroundProgramParams> _backgroundProgram{
            {"FresnelEnvironment_backgroundProgram.vert", "FresnelEnvironment_backgroundProgram.frag"}};
        struct alignas(16) ObjectProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float ior{};
            alignas(16) int displayMode{};
        };
        Pass<ObjectProgramParams> _objectProgram{
            {"FresnelEnvironment_objectProgram.vert", "FresnelEnvironment_objectProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateSphere(64, 48, 1.6f), Geometry::VertexFormat::PositionNormal,
                                  _sphereArray, _indexCount));
            EX_ASSIGN(_environment, pixels(Sandbox::Environment::FresnelCube(), VK_FORMAT_R8G8B8A8_UNORM));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            start();

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            bindings.textures[0] = _environment;

            use(_backgroundProgram);

            _backgroundProgram.params.inverseProjection = glm::inverse(projection);
            _backgroundProgram.params.inverseView = glm::inverse(view);
            select(_screenArray);
            EX_TRY(vertices(3));

            use(_objectProgram);
            _objectProgram.params.viewProjection = projection * view;
            _objectProgram.params.model = glm::mat4(1.0f);
            _objectProgram.params.cameraPosition = _camera.getCameraPosition();

            _objectProgram.params.ior = _settings.ior;
            _objectProgram.params.displayMode = _settings.displayMode;
            select(_sphereArray);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawFresnelEnvironment(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 6.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _sphereArray;
        Mesh _screenArray;
        Texture* _environment{};

        uint32_t _indexCount{};
        Sandbox::UI::FresnelEnvironmentSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
