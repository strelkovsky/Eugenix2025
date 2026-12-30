#pragma once
#include "Engine/Math/Cubemap.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevPointShadow43App final : public RasterLesson
    {
      public:
        OGLDevPointShadow43App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ShadowProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightPosition{};
        };
        Pass<ShadowProgramParams> _shadowProgram{
            {"PointShadow_shadowProgram.vert", "PointShadow_shadowProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) float lightFar{};
            alignas(16) int shadows{};
            alignas(16) int marker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"PointShadow_sceneProgram.vert", "PointShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) int face{};
            alignas(16) float lightFar{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"PointShadow_previewProgram.vert", "PointShadow_previewProgram.frag"}};
        Texture* _z{};

      protected:
        Status prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            EX_ASSIGN(_shadowCube, texture({shadowSize, shadowSize}, VK_FORMAT_R32_SFLOAT, 6));
            _shadowCube->nearest = true;
            EX_ASSIGN(_z, texture({shadowSize, shadowSize}, depthFormat));
            return {};
        }
        void update(float dt) override
        {
            moveCamera(_camera, dt);
            if (_settings.animateLight)
            {
                _time += dt;
                _settings.lightPosition.x = 1.8f * std::cos(_time);
                _settings.lightPosition.z = 1.8f * std::sin(_time);
            }
        }
        Status drawSample() override
        {
            const auto& objects = Sandbox::Scenes::PointShadowRoom();

            const auto shadowMatrices =
                Math::Cubemap::ViewProjectionsNO(_settings.lightPosition, 0.1f, lightFar);

            use(_shadowProgram);
            _shadowProgram.params.lightPosition = _settings.lightPosition;
            select(_meshVao);
            for (int face = 0; face < 6; ++face)
            {
                clearColor(lightFar * 4.f, 0, 0, 0);
                EX_TRY(begin({_shadowCube}, _z, false, nullptr, face));
                _shadowProgram.params.lightViewProjection = shadowMatrices[face];
                EX_TRY(drawTintedScene(_shadowProgram, objects, _indexCount));
                end();
            }

            sample(_shadowCube);
            clearColor(0.035f, 0.05f, 0.075f, 1);
            EX_TRY(start());
            bindings.textures[0] = _shadowCube;
            if (_settings.viewMode > 0)
            {
                use(_previewProgram);
                _previewProgram.params.face = _settings.viewMode - 1;
                _previewProgram.params.lightFar = lightFar;
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                const auto vp =
                    perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                    _camera.CalculateViewMatrix();
                use(_sceneProgram);
                _sceneProgram.params.viewProjection = vp;
                _sceneProgram.params.lightPosition = _settings.lightPosition;
                _sceneProgram.params.lightFar = lightFar;
                _sceneProgram.params.bias = _settings.bias;
                _sceneProgram.params.shadows = _settings.shadows;
                _sceneProgram.params.marker = false;
                select(_meshVao);
                EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));
                const auto marker =
                    glm::scale(glm::translate(glm::mat4(1), _settings.lightPosition), glm::vec3(0.1f));
                _sceneProgram.params.model = marker;
                _sceneProgram.params.marker = true;
                EX_TRY(indexed(_indexCount));
            }

            end();
            return {};
        }
        Status drawGui() override
        {
            Sandbox::UI::DrawPointShadow(_settings);
            return {};
        }

      private:
        static constexpr int shadowSize = 512;
        static constexpr float lightFar = 18.0f;
        Camera _camera{glm::vec3(7, 5.5f, 11), glm::vec3(0, 1, 0), -122.0f, -20.0f, 4.0f, 0.12f};
        Texture* _shadowCube{};

        void sampleResources(ResourceCatalog& list) override
        {
            list.add("Point shadow cube", _shadowCube);
        }


        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};
        Sandbox::UI::PointShadowSettings _settings;
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
