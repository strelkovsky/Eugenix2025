#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevDirectionalShadow47App final : public RasterLesson
    {
      public:
        OGLDevDirectionalShadow47App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"DirectionalShadow_depthProgram.vert", "DirectionalShadow_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) int pcf{};
            alignas(16) int showCoverage{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"DirectionalShadow_sceneProgram.vert", "DirectionalShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            int unused{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"DirectionalShadow_previewProgram.vert", "DirectionalShadow_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            EX_ASSIGN(_shadowMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
                _angle += dt * 0.5f;
        }
        Result<> drawSample() override
        {
            const auto objects = Sandbox::Scenes::DirectionalShadowScene(_angle);

            const float az = glm::radians(_settings.azimuth), el = glm::radians(_settings.elevation);
            const glm::vec3 toLight = glm::normalize(
                glm::vec3(std::cos(el) * std::cos(az), std::sin(el), std::cos(el) * std::sin(az)));

            const auto lightVP = orthoNO(-_settings.extent, _settings.extent, -_settings.extent,
                                         _settings.extent, 0.1f, 35.0f) *
                                 glm::lookAt(toLight * 17.0f, glm::vec3(0), glm::vec3(0, 1, 0));
            const auto viewVP =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);
            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightVP;
            select(_meshVao);
            EX_TRY(drawTintedScene(_depthProgram, objects, _indexCount));
            end();
            sample(_shadowMap);

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            bindings.textures[0] = _shadowMap;
            if (_settings.viewMode == 1)
            {
                bindings.textures[1] = _shadowMap;
                use(_previewProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                bindings.compareMask = 1;
                use(_sceneProgram);
                _sceneProgram.params.viewProjection = viewVP;
                _sceneProgram.params.lightViewProjection = lightVP;
                _sceneProgram.params.lightDirection = toLight;
                _sceneProgram.params.bias = _settings.bias;
                _sceneProgram.params.pcf = _settings.pcf;
                _sceneProgram.params.showCoverage = _settings.coverage;
                select(_meshVao);
                EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));
            }

            end();
            return {};
        }
        Result<> drawGui() override
        {
            Sandbox::UI::DrawDirectionalShadow(_settings, shadowSize);
            return {};
        }

      private:
        static constexpr int shadowSize = 256;
        Camera _camera{glm::vec3(7, 7, 13), glm::vec3(0, 1, 0), -118.0f, -25.0f, 4.0f, 0.12f};
        Texture* _shadowMap{};

        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};

        Sandbox::UI::DirectionalShadowSettings _settings;
        float _angle{};
    };
} // namespace Eugenix::Vulkan::Tutorial
