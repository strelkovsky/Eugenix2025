#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"
#include "SandboxCommon/Imaging/Patterns.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevProjectedTexture67App final : public RasterLesson
    {
      public:
        OGLDevProjectedTexture67App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ProjectedTexture_depthProgram.vert", "ProjectedTexture_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 projectorViewProjection{};
            alignas(16) glm::vec3 projectorPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float intensity{};
            alignas(16) float depthBias{};
            alignas(16) int projectionEnabled{};
            alignas(16) int useOcclusion{};
            alignas(16) int displayMode{};
            alignas(16) int splitView{};
            alignas(16) float screenWidth{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ProjectedTexture_sceneProgram.vert", "ProjectedTexture_sceneProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));
            EX_ASSIGN(_pattern, pixels(Sandbox::Patterns::Projector(), VK_FORMAT_R8G8B8A8_SRGB, true));
            EX_ASSIGN(_depthMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _time += deltaTime;
            }
        }

        Result<> drawSample() override
        {
            const auto& objects = Sandbox::Scenes::ProjectorScene();

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }

            const glm::vec3 projectorPosition(_settings.projectorPosition.x +
                                                  (_settings.animate ? std::sin(_time * 0.5f) * 1.5f : 0.0f),
                                              _settings.projectorPosition.y, _settings.projectorPosition.z);
            const auto projectorViewProjection =
                perspectiveNO(glm::radians(_settings.fov), 1.0f, 0.2f, 25.0f) *
                glm::lookAt(projectorPosition, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _depthMap);

            use(_depthProgram);
            _depthProgram.params.lightViewProjection = projectorViewProjection;
            select(_meshArray);
            EX_TRY(drawTintedScene(_depthProgram, objects, _indexCount));
            end();
            sample(_depthMap);

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            bindings.compareMask = 2;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.projectorViewProjection = projectorViewProjection;
            _sceneProgram.params.projectorPosition = projectorPosition;

            _sceneProgram.params.intensity = _settings.intensity;
            _sceneProgram.params.depthBias = _settings.bias;
            _sceneProgram.params.projectionEnabled = _settings.enabled;
            _sceneProgram.params.useOcclusion = _settings.occlusion;
            _sceneProgram.params.displayMode = _settings.displayMode;
            _sceneProgram.params.splitView = _settings.splitView;
            _sceneProgram.params.screenWidth = float(width());
            bindings.textures[0] = _pattern;
            bindings.textures[1] = _depthMap;
            select(_meshArray);
            EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawProjectedTexture(_settings);
            return {};
        }

      private:
        static constexpr int shadowSize = 1024;
        Camera _camera{
            glm::vec3(6.0f, 4.5f, 10.0f), glm::vec3(0.0f, 1.0f, 0.0f), -120.0f, -19.0f, 4.0f, 0.12f};
        Mesh _meshArray;

        Texture* _pattern{};
        Texture* _depthMap{};
        Sandbox::UI::ProjectedTextureSettings _settings;
        uint32_t _indexCount{};
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
