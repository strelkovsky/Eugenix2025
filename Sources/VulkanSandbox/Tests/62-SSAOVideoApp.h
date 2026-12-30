#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/SSAO.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSSAOVideo62App final : public RasterLesson
    {
      public:
        OGLDevSSAOVideo62App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryParams> _geometry{{"SSAOVideo_geometry.vert", "SSAOVideo_geometry.frag"}};
        struct alignas(16) AoParams
        {
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) Sampling::SSAOKernel<64> kernel{};
            alignas(16) float radius{};
            alignas(16) float bias{};
            alignas(16) float distanceScale{};
            alignas(16) float occlusionScale{};
        };
        Pass<AoParams> _ao{{"SSAOVideo_ao.vert", "SSAOVideo_ao.frag"}};
        struct alignas(16) BlurParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) float radius{};
        };
        Pass<BlurParams> _blur{{"SSAOVideo_blur.vert", "SSAOVideo_blur.frag"}};
        struct alignas(16) FinalParams
        {
            alignas(16) glm::mat4 view{};
            alignas(16) int displayMode{};
            alignas(16) float intensity{};
            alignas(16) float screenWidth{};
        };
        Pass<FinalParams> _final{{"SSAOVideo_final.vert", "SSAOVideo_final.frag"}};
        Texture *_position{}, *_normal{}, *_albedo{}, *_raw{}, *_filtered{};

        void sampleResources(ResourceCatalog& list) override
        {
            list.gbuffer(_normal, _albedo, _position);
            list.transient("SSAO raw", _raw);
            list.transient("SSAO filtered", _filtered);
        }

        Status resizeSample() override
        {

            EX_ASSIGN(_normal, texture(extent));
            EX_ASSIGN(_position, texture(extent, VK_FORMAT_D32_SFLOAT));
            EX_ASSIGN(_albedo, texture(extent, VK_FORMAT_R8G8B8A8_UNORM));
            EX_ASSIGN(_raw, texture(extent, VK_FORMAT_R16_SFLOAT));
            EX_ASSIGN(_filtered, texture(extent, VK_FORMAT_R16_SFLOAT));
            for (auto target : {_position, _normal, _albedo, _raw, _filtered})
                target->nearest = true;
            return {};
        }

      protected:
        Status prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));
            EX_TRY(createKernelAndNoise());
            return {};
        }

        void update(float deltaTime) override
        {
            moveCamera(_camera, deltaTime);
            if (_settings.animate)
            {
                _time += deltaTime;
            }
        }

        Status drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            const auto inverseProjection = glm::inverse(projection);

            EX_TRY(begin({_normal, _albedo}, _position));

            clearColor(0.0f, 0.0f, 0.0f, 0.0f);

            use(_geometry);
            _geometry.params.view = view;
            _geometry.params.projection = projection;
            select(_meshArray);
            EX_TRY(drawTintedScene(_geometry, Sandbox::Scenes::SSAORoom(_time), _indexCount));
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);

            select(_screenArray);
            bindings.textures[0] = _position;
            bindings.textures[1] = _normal;
            bindings.textures[2] = _noise;
            EX_TRY(begin({_raw}));
            use(_ao);

            _ao.params.projection = projection;
            _ao.params.inverseProjection = inverseProjection;
            _ao.params.radius = _settings.radius;
            _ao.params.bias = _settings.bias;
            _ao.params.distanceScale = _settings.distanceScale;
            _ao.params.occlusionScale = _settings.occlusionScale;
            EX_TRY(vertices(3));

            end();
            sample(_raw);
            EX_TRY(begin({_filtered}));
            use(_blur);

            _blur.params.inverseProjection = inverseProjection;
            _blur.params.radius = _settings.radius;
            bindings.textures[2] = _raw;

            EX_TRY(vertices(3));

            end();
            sample(_filtered);
            EX_TRY(start(false));
            use(_final);
            bindings.textures[2] = _albedo;
            bindings.textures[3] = _raw;
            bindings.textures[4] = _filtered;

            _final.params.view = view;
            _final.params.displayMode = _settings.displayMode;
            _final.params.intensity = _settings.intensity;
            _final.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Status drawGui() override
        {
            Sandbox::UI::DrawSSAOVideo(_settings);
            return {};
        }

      private:
        Status createKernelAndNoise()
        {
            const auto samples = Sandbox::SSAO::CreateKernelAndNoise();
            _ao.params.kernel = samples.kernel;
            EX_ASSIGN(_noise, pixels(samples.noise, VK_FORMAT_R8G8B8A8_UNORM));
            _noise->repeat = true;
            _noise->nearest = true;
            return {};
        }

        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};

        Mesh _meshArray;
        Mesh _screenArray;
        Texture* _noise{};

        uint32_t _indexCount{};
        float _time{};
        Sandbox::UI::SSAOVideoSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
