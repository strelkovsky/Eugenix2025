#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLShadowMappingApp final : public RasterLesson
    {
      public:
        LearnOpenGLShadowMappingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ShadowMapping_depthProgram.vert", "ShadowMapping_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float depthBias{};
            alignas(16) float pcfRadius{};
            alignas(16) float screenWidth{};
            alignas(16) int slopeBias{};
            alignas(16) int usePCF{};
            alignas(16) int viewMode{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ShadowMapping_sceneProgram.vert", "ShadowMapping_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) float previewMin{};
            alignas(16) float previewMax{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"ShadowMapping_previewProgram.vert", "ShadowMapping_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));

            EX_ASSIGN(_shadowMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        Result<> drawSample() override
        {
            const auto objects = Sandbox::Scenes::ShadowMapping(_angle);

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            const float azimuth = glm::radians(_settings.lightAzimuth);
            const float elevation = glm::radians(_settings.lightElevation);
            const glm::vec3 toLight =
                glm::normalize(glm::vec3(std::cos(elevation) * std::cos(azimuth), std::sin(elevation),
                                         std::cos(elevation) * std::sin(azimuth)));
            const auto lightViewProjection =
                orthoNO(-_settings.extent, _settings.extent, -_settings.extent, _settings.extent, 0.1f,
                        35.0f) *
                glm::lookAt(toLight * 15.0f, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);

            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightViewProjection;
            select(_meshArray);
            EX_TRY(drawTintedScene(_depthProgram, objects.floor, _indexCount));
            if (_settings.frontFaceCulling)
            {

                _depthProgram.program.cull = VK_CULL_MODE_FRONT_BIT;
            }
            EX_TRY(drawTintedScene(_depthProgram, objects.cubes, _indexCount));
            end();
            sample(_shadowMap);
            if (_settings.frontFaceCulling)
            {
                _depthProgram.program.cull = VK_CULL_MODE_NONE;
            }

            clearColor(0.035f, 0.050f, 0.075f, 1.0f);
            start();
            if (_settings.viewMode == 4)
            {

                bindings.textures[1] = _shadowMap;

                use(_previewProgram);

                _previewProgram.params.previewMin = _settings.previewMin;
                _previewProgram.params.previewMax = _settings.previewMax;
                select(_screenArray);
                EX_TRY(vertices(3));

                end();
                return {};
            }

            bindings.textures[0] = _shadowMap;
            bindings.compareMask = 1;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightViewProjection = lightViewProjection;
            _sceneProgram.params.lightDirection = toLight;

            _sceneProgram.params.depthBias = _settings.bias;
            _sceneProgram.params.slopeBias = _settings.slopeBias;
            _sceneProgram.params.pcfRadius = _settings.pcfRadius;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.usePCF = _settings.pcf;
            _sceneProgram.params.viewMode = _settings.viewMode;
            select(_meshArray);
            EX_TRY(drawTintedScene(_sceneProgram, objects.floor, _indexCount));
            EX_TRY(drawTintedScene(_sceneProgram, objects.cubes, _indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawShadowMapping(_settings, shadowSize);
            return {};
        }

      private:
        static constexpr int shadowSize = 512;
        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture* _shadowMap{};

        uint32_t _indexCount{};
        Sandbox::UI::ShadowMappingSettings _settings;
        float _angle{};
    };
} // namespace Eugenix::Vulkan::Tutorial
