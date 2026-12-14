#pragma once
#include "SandboxCommon/Math/ShadowCascades.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevCascadedShadow49App final : public RasterLesson
    {
      public:
        OGLDevCascadedShadow49App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"CascadedShadow_depthProgram.vert", "CascadedShadow_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 lightVP[4]{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) glm::vec2 splitDistances{};
            alignas(16) float farDistance{};
            alignas(16) float bias{};
            alignas(16) int pcf{};
            alignas(16) int singleMap{};
            alignas(16) int showCascades{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"CascadedShadow_sceneProgram.vert", "CascadedShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            int unused{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"CascadedShadow_previewProgram.vert", "CascadedShadow_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            for (auto& shadow : _shadows)
                EX_ASSIGN(shadow, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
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
            const auto objects = Sandbox::Scenes::CascadedShadowScene(_angle);

            const float aspect = float(width()) / float(height());
            const auto view = _camera.CalculateViewMatrix();
            const auto projection = perspectiveNO(glm::radians(fov), aspect, nearPlane, farPlane);
            const glm::vec3 toLight = glm::normalize(glm::vec3(-3, 7, 4));
            const auto lightView = glm::lookAt(toLight * 100.0f, glm::vec3(0), glm::vec3(0, 1, 0));
            const auto cascades =
                Sandbox::FitShadowCascades(view, lightView, glm::radians(fov), aspect,
                                           {nearPlane, _settings.splitNear, _settings.splitMiddle, farPlane});
            if (!cascades)
                return fail(ErrorKind::InvalidState, "Invalid shadow frustum");
            const auto& lightVP = *cascades;

            use(_depthProgram);
            select(_meshVao);
            for (size_t i = 0; i < _shadows.size(); ++i)
            {
                begin({}, _shadows[i]);
                _depthProgram.params.lightViewProjection = lightVP[i];
                EX_TRY(drawTintedScene(_depthProgram, objects, _indexCount));
                end();
                sample(_shadows[i]);
            }

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            for (int i = 0; i < 4; ++i)
                bindings.textures[i] = _shadows[i];
            if (_settings.viewMode >= 3)
            {
                bindings.textures[4] = _shadows[_settings.viewMode - 3];
                use(_previewProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                bindings.compareMask = 15;
                use(_sceneProgram);
                _sceneProgram.params.view = view;
                _sceneProgram.params.projection = projection;

                for (int i = 0; i < 4; ++i)
                    _sceneProgram.params.lightVP[i] = lightVP[i];
                _sceneProgram.params.lightDirection = toLight;
                _sceneProgram.params.splitDistances = glm::vec2(_settings.splitNear, _settings.splitMiddle);
                _sceneProgram.params.farDistance = farPlane;
                _sceneProgram.params.bias = _settings.bias;
                _sceneProgram.params.pcf = _settings.pcf;
                _sceneProgram.params.singleMap = _settings.viewMode == 1;
                _sceneProgram.params.showCascades = _settings.viewMode == 2;
                select(_meshVao);
                EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));
            }

            end();
            return {};
        }
        Result<> drawGui() override
        {
            Sandbox::UI::DrawCascadedShadow(_settings, farPlane);
            return {};
        }

      private:
        static constexpr int shadowSize = 512;
        static constexpr float fov = 45.0f, nearPlane = 0.1f, farPlane = 55.0f;
        Camera _camera{glm::vec3(0, 5.5f, 14), glm::vec3(0, 1, 0), -90.0f, -16.0f, 5.0f, 0.12f};
        std::array<Texture*, 4> _shadows{};

        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};
        Sandbox::UI::CascadedShadowSettings _settings;
        float _angle{};
    };
} // namespace Eugenix::Vulkan::Tutorial
