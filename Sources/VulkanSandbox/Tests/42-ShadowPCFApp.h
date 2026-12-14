#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevPCF42App final : public RasterLesson
    {
      public:
        OGLDevPCF42App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ShadowPCF_depthProgram.vert", "ShadowPCF_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) float radius{};
            alignas(16) int mode{};
            alignas(16) float screenWidth{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ShadowPCF_sceneProgram.vert", "ShadowPCF_sceneProgram.frag"}};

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
                _time += dt;
        }
        Result<> drawSample() override
        {
            const auto objects = Sandbox::Scenes::PCFScene(_time);

            const glm::vec3 toLight = glm::normalize(glm::vec3(-3.0f, 7.0f, 4.0f));
            const auto lightViewProjection =
                orthoNO(-6.5f, 6.5f, -6.5f, 6.5f, 0.1f, 25.0f) *
                glm::lookAt(toLight * 12.0f, glm::vec3(0, 0, 0), glm::vec3(0, 1, 0));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);
            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightViewProjection;
            select(_meshVao);
            EX_TRY(drawTintedScene(_depthProgram, objects, _indexCount));
            end();
            sample(_shadowMap);

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            bindings.compareMask = 1;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightViewProjection = lightViewProjection;
            _sceneProgram.params.lightDirection = toLight;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.mode = _settings.mode;
            _sceneProgram.params.bias = _settings.bias;
            _sceneProgram.params.radius = _settings.radius;
            bindings.textures[0] = _shadowMap;
            select(_meshVao);
            EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            Sandbox::UI::DrawShadowPCF(_settings);
            return {};
        }

      private:
        static constexpr int shadowSize = 256;
        Camera _camera{glm::vec3(5, 5, 9), glm::vec3(0, 1, 0), -119.0f, -25.0f, 4.0f, 0.12f};
        Texture* _shadowMap{};

        Mesh _meshVao;

        uint32_t _indexCount{};
        Sandbox::UI::ShadowPCFSettings _settings;
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
