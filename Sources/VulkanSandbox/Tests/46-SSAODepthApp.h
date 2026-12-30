#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/SSAO.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSSAO46App final : public RasterLesson
    {
      public:
        OGLDevSSAO46App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryParams> _geometry{{"SSAODepth_geometry.vert", "SSAODepth_geometry.frag"}};
        struct alignas(16) AoParams
        {
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) Sampling::SSAOKernel<32> kernel{};
            alignas(16) float radius{};
            alignas(16) float bias{};
        };
        Pass<AoParams> _ao{{"SSAODepth_ao.vert", "SSAODepth_ao.frag"}};
        struct alignas(16) BlurParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) float radius{};
        };
        Pass<BlurParams> _blur{{"SSAODepth_blur.vert", "SSAODepth_blur.frag"}};
        struct alignas(16) FinalParams
        {
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) int mode{};
            alignas(16) float intensity{};
            alignas(16) float screenWidth{};
        };
        Pass<FinalParams> _final{{"SSAODepth_final.vert", "SSAODepth_final.frag"}};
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

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            _ao.params.kernel = Sandbox::SSAO::CreateKernel();
            return {};
        }
        void update(float dt) override
        {
            moveCamera(_camera, dt);
            if (_settings.animate)
                _time += dt;
        }

        Status drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            const auto inverseProjection = glm::inverse(projection);

            EX_TRY(begin({_normal, _albedo}, _position));
            clearColor(0, 0, 0, 0);
            use(_geometry);
            _geometry.params.view = view;
            _geometry.params.projection = projection;
            select(_meshVao);
            EX_TRY(drawTintedScene(_geometry, Sandbox::Scenes::SSAORoom(_time), _indexCount));
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            select(_screenVao);
            bindings.textures[0] = _position;
            bindings.textures[1] = _normal;
            EX_TRY(begin({_raw}));
            use(_ao);
            _ao.params.projection = projection;
            _ao.params.inverseProjection = inverseProjection;
            _ao.params.radius = _settings.radius;
            _ao.params.bias = _settings.bias;
            EX_TRY(vertices(3));
            end();
            sample(_raw);
            EX_TRY(begin({_filtered}));
            use(_blur);
            _blur.params.inverseProjection = inverseProjection;
            bindings.textures[2] = _raw;
            _blur.params.radius = _settings.radius;
            EX_TRY(vertices(3));
            end();
            sample(_filtered);
            EX_TRY(start(false));
            use(_final);
            bindings.textures[2] = _albedo;
            bindings.textures[3] = _raw;
            bindings.textures[4] = _filtered;

            _final.params.view = view;
            _final.params.inverseProjection = inverseProjection;
            _final.params.mode = _settings.mode;
            _final.params.intensity = _settings.intensity;
            _final.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Status drawGui() override
        {
            Sandbox::UI::DrawSSAODepth(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(6, 5, 9), glm::vec3(0, 1, 0), -123.0f, -24.0f, 4.0f, 0.12f};

        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};
        Sandbox::UI::SSAOSettings _settings;
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
