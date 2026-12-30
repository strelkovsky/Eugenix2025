#pragma once
#include "Engine/Math/Cubemap.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLPointShadowsApp final : public RasterLesson
    {
      public:
        LearnOpenGLPointShadowsApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.geometryShader = true;
        }

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float farPlane{};
            alignas(16) float bias{};
            alignas(16) float pcfRadius{};
            alignas(16) float screenWidth{};
            alignas(16) int shadowsEnabled{};
            alignas(16) int usePCF{};
            alignas(16) int viewMode{};
            alignas(16) int marker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"PointShadows_sceneProgram.vert", "PointShadows_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) int face{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"PointShadows_previewProgram.vert", "PointShadows_previewProgram.frag"}};
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float farPlane{};
            alignas(16) Math::Cubemap::Matrices shadowMatrices{};
        };
        Pass<DepthProgramParams> _depthProgram{{"PointShadows_depthProgram.vert",
                                                "PointShadows_depthProgram.frag",
                                                "PointShadows_depthProgram.geom"}};

      protected:
        Status prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));

            EX_ASSIGN(_depthCube, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 6));
            return {};
        }

        void update(float deltaTime) override
        {
            moveCamera(_camera, deltaTime);
            if (_settings.animateLight)
            {
                _time += deltaTime;
            }
        }

        Status drawSample() override
        {
            const auto& objects = Sandbox::Scenes::PointShadowRoom();

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            const glm::vec3 lightPosition =
                _settings.lightPosition +
                glm::vec3(_settings.animateLight ? 1.2f * std::cos(_time * 0.6f) : 0.0f, 0.0f,
                          _settings.animateLight ? 1.2f * std::sin(_time * 0.6f) : 0.0f);
            EX_TRY(begin({}, _depthCube));

            use(_depthProgram);
            _depthProgram.params.lightPosition = lightPosition;
            _depthProgram.params.farPlane = farPlane;
            _depthProgram.params.shadowMatrices =
                Math::Cubemap::ViewProjectionsNO(lightPosition, nearPlane, farPlane);
            select(_meshArray);
            EX_TRY(drawTintedScene(_depthProgram, objects, _indexCount));
            end();
            sample(_depthCube);

            clearColor(0.035f, 0.050f, 0.075f, 1.0f);
            EX_TRY(start());

            bindings.textures[0] = _depthCube;
            if (_settings.viewMode >= 3)
            {

                use(_previewProgram);

                _previewProgram.params.face = _settings.viewMode - 3;
                select(_screenArray);
                EX_TRY(vertices(3));

                end();
                return {};
            }

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightPosition = lightPosition;

            _sceneProgram.params.farPlane = farPlane;
            _sceneProgram.params.bias = _settings.bias;
            _sceneProgram.params.pcfRadius = _settings.pcfRadius;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.shadowsEnabled = _settings.shadows;
            _sceneProgram.params.usePCF = _settings.pcf;
            _sceneProgram.params.viewMode = _settings.viewMode;
            _sceneProgram.params.marker = false;
            select(_meshArray);
            EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));

            const auto marker = Sandbox::Scenes::PointShadowMarker(lightPosition);
            _sceneProgram.params.marker = true;
            EX_TRY(drawTintedScene(_sceneProgram, marker, _indexCount));

            end();
            return {};
        }

        Status drawGui() override
        {
            Sandbox::UI::DrawPointShadows(_settings, shadowSize);
            return {};
        }

      private:
        static constexpr int shadowSize = 512;
        static constexpr float nearPlane = 0.1f;
        static constexpr float farPlane = 18.0f;
        Camera _camera{
            glm::vec3(7.0f, 5.5f, 11.0f), glm::vec3(0.0f, 1.0f, 0.0f), -122.0f, -20.0f, 4.0f, 0.12f};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture* _depthCube{};

        void sampleResources(ResourceCatalog& list) override
        {
            list.add("Point shadow cube", _depthCube);
        }

        Sandbox::UI::PointShadowsSettings _settings;
        uint32_t _indexCount{};
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
