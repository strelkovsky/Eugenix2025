#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Materials.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLPBRIBLApp final : public RasterLesson
    {
      public:
        LearnOpenGLPBRIBLApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float environmentIntensity{};
            alignas(16) int iblMode{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float lightIntensity{};
            alignas(16) float metallic{};
            alignas(16) float roughness{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"PBRIBL.vert", "PBRIBL.frag"}};
        struct alignas(16) ConvolutionParams
        {
            alignas(16) int mode{};
            alignas(16) float roughness{};
        };
        Kernel<ConvolutionParams> _convolution{"PBRIBL_convolution.comp"};
        struct alignas(16) BrdfIntegrationParams
        {
            int unused{};
        };
        Kernel<BrdfIntegrationParams> _brdfIntegration{"PBRIBL_brdfIntegration.comp"};
        Texture *_diffuse{}, *_specular{}, *_brdf{};
        bool _ready{};

        void sampleResources(ResourceCatalog& list) override
        {
            list.add("IBL specular", _specular);
            list.add("IBL diffuse", _diffuse);
            list.add("BRDF lookup", _brdf);
        }

        Result<> precomputeEnvironment()
        {
            _diffuse->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings.output = _diffuse;
            _convolution.params.mode = 0;
            EX_TRY(run(_convolution, 4, 4, 6));
            sample(_diffuse);
            _specular->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings.output = _specular;
            _convolution.params.mode = 1;
            for (uint32_t level = 0; level < _specular->levels; ++level)
            {
                const uint32_t groups = ((128u >> level) + 7) / 8;
                bindings.outputLevel = level;
                _convolution.params.roughness = float(level) / float(_specular->levels - 1);
                EX_TRY(run(_convolution, groups, groups, 6));
            }
            sample(_specular);
            _brdf->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings.output = _brdf;
            bindings.outputLevel = 0;
            EX_TRY(run(_brdfIntegration, 16, 16));
            sample(_brdf);
            bindings.output = nullptr;
            _ready = true;
            return {};
        }

      protected:
        void shadersReloaded(const std::set<std::string>& changed, const PipelineStats&) override
        {
            if (changed.contains("PBRIBL_convolution.comp") || changed.contains("PBRIBL_brdfIntegration.comp"))
                _ready = false;
        }

        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Sandbox::Scenes::PBRSphereMesh().data, Geometry::VertexFormat::PositionNormal,
                                  _array, _indexCount));

            EX_ASSIGN(_diffuse, texture({32, 32}, hdr, 6));
            EX_ASSIGN(_specular, texture({128, 128}, hdr, 6, VK_SAMPLE_COUNT_1_BIT, 5));
            EX_ASSIGN(_brdf, texture({128, 128}));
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

            if (!_ready)
                EX_TRY(precomputeEnvironment());
            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();

            bindings.textures = {_diffuse, _specular, _brdf};
            use(_program);

            _program.params.environmentIntensity = _settings.environmentIntensity;
            _program.params.iblMode = _settings.iblMode;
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
            Sandbox::UI::DrawPBRIBL(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 22.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 6.0f, 0.12f};

        Mesh _array;

        Sandbox::UI::PBRIBLSettings _settings;
        Render::RenderQueue _sphereQueue;
        uint32_t _indexCount{};

        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
