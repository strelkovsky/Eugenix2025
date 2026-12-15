#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Materials.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLPBRLightingApp final : public RasterLesson
    {
      public:
        LearnOpenGLPBRLightingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float lightIntensity{};
            alignas(16) float metallic{};
            alignas(16) float roughness{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"PBRLighting.vert", "PBRLighting.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Sandbox::Scenes::PBRSphereMesh().data, Geometry::VertexFormat::PositionNormal,
                                  _array, _indexCount));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animateLight)
            {
                _time += deltaTime;
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const auto light = Sandbox::Scenes::PBRLightPosition(
                _settings.lightPosition, _settings.animateLight, _time);

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightPosition = light;
            _program.params.lightIntensity = _settings.lightIntensity;
            _program.params.albedo = _settings.albedo;
            _program.params.exposure = _settings.exposure;
            _program.params.displayMode = _settings.displayMode;
            select(_array);

            Sandbox::Scenes::QueuePBRGrid(_sphereQueue, _camera.getCameraPosition(),
                                          {viewProjection, Math::Frustum::NearNO,
                                           _stats.queue.frustumCulling, &_queueDebug});
            EX_TRY(drawQueue(_program, _sphereQueue, _indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawPBRLighting(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 22.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 6.0f, 0.12f};
        Mesh _array;

        Sandbox::UI::PBRLightingSettings _settings;
        Render::RenderQueue _sphereQueue;
        uint32_t _indexCount{};
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
