#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLAdvancedLightingApp final : public RasterLesson
    {
      public:
        LearnOpenGLAdvancedLightingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float phongExponent{};
            alignas(16) float blinnMultiplier{};
            alignas(16) float specularStrength{};
            alignas(16) float screenWidth{};
            alignas(16) int viewMode{};
            alignas(16) int specularOnly{};
            alignas(16) int showPattern{};
            alignas(16) int unlit{};
        };
        Pass<ProgramParams> _program{{"AdvancedLighting.vert", "AdvancedLighting.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));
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
            const glm::vec3 lightPosition =
                _settings.lightPosition +
                glm::vec3(_settings.animateLight ? 1.6f * std::sin(_time * 0.6f) : 0.0f, 0.0f, 0.0f);
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightPosition = lightPosition;
            _program.params.phongExponent = _settings.phongExponent;
            _program.params.blinnMultiplier = _settings.blinnMultiplier;
            _program.params.specularStrength = _settings.specularStrength;
            _program.params.screenWidth = float(width());
            _program.params.viewMode = _settings.viewMode;
            _program.params.specularOnly = _settings.specularOnly;
            _program.params.showPattern = _settings.showPattern;
            select(_meshArray);

            for (const auto& object : Sandbox::Scenes::AdvancedLighting(lightPosition))
            {
                _program.params.model = object.model;
                _program.params.unlit = object.surface == Sandbox::Scenes::Surface::Emissive;
                EX_TRY(indexed(_indexCount));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawAdvancedLighting(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 3.4f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -26.0f, 3.0f, 0.12f};
        Mesh _meshArray;

        Sandbox::UI::AdvancedLightingSettings _settings;
        uint32_t _indexCount{};
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
