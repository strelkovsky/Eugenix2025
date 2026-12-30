#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevDeferred37App final : public RasterLesson
    {
      public:
        OGLDevDeferred37App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _directionalProgram.program.blend = Blend::Add;
            _directionalProgram.program.useDepth = false;
            _pointProgram.program.blend = Blend::Add;
            _pointProgram.program.useDepth = false;
            _pointProgram.program.cull = VK_CULL_MODE_FRONT_BIT;
            _config.vulkan.features.depthClamp = true;
            _stencilProgram.program.stencil = Stencil::Volume;
            _stencilProgram.program.depthWrite = false;
            _pointProgram.program.stencil = Stencil::Inside;
            _config.vulkan.demoteToHelper = true;
        }

      private:
        struct alignas(16) GeometryProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryProgramParams> _geometryProgram{
            {"DeferredStencil_geometryProgram.vert", "DeferredStencil_geometryProgram.frag"}};
        struct alignas(16) DirectionalProgramParams
        {
            alignas(16) glm::vec2 screenSize{};
            alignas(16) glm::vec3 eyePosition{};
        };
        Pass<DirectionalProgramParams> _directionalProgram{
            {"DeferredStencil_directionalProgram.vert", "DeferredStencil_directionalProgram.frag"}};
        struct alignas(16) PointProgramParams
        {
            alignas(16) glm::mat4 transform{};
            alignas(16) glm::vec2 screenSize{};
            alignas(16) glm::vec3 eyePosition{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 lightColor{};
            alignas(16) float intensity{};
        };
        Pass<PointProgramParams> _pointProgram{
            {"DeferredStencil_pointProgram.vert", "DeferredStencil_pointProgram.frag"}};
        struct alignas(16) StencilProgramParams
        {
            alignas(16) glm::mat4 transform{};
        };
        Pass<StencilProgramParams> _stencilProgram{
            {"DeferredStencil_stencilProgram.vert", "DeferredStencil_stencilProgram.frag"}};
        struct alignas(16) PresentProgramParams
        {
            int unused{};
        };
        Pass<PresentProgramParams> _presentProgram{
            {"DeferredStencil_presentProgram.vert", "DeferredStencil_presentProgram.frag"}};
        Texture *_position{}, *_normal{}, *_albedo{}, *_uv{};

        void sampleResources(ResourceCatalog& list) override
        {
            list.gbuffer(_normal, _albedo, _position, _uv);
        }

        Status resizeSample() override
        {

            EX_ASSIGN(_position, texture(extent));
            EX_ASSIGN(_normal, texture(extent));
            EX_ASSIGN(_albedo, texture(extent, VK_FORMAT_R8G8B8A8_UNORM));
            EX_ASSIGN(_uv, texture(extent, VK_FORMAT_R16G16_SFLOAT));
            EX_ASSIGN(_lighting, texture(extent));
            for (auto target : {_position, _normal, _albedo, _uv, _lighting})
                target->nearest = true;
            return {};
        }
        Texture* _lighting{};

      protected:
        Status prepareSample() override
        {

            EX_TRY(uploadGeometry(Sandbox::Scenes::DeferredCube().data, Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            EX_ASSIGN(_checkerTexture, pixels(Sandbox::Patterns::DeferredChecker(), VK_FORMAT_R8G8B8A8_UNORM));
            _checkerTexture->repeat = true;
            EX_TRY(uploadGeometry(Geometry::CreateSphere(32, 24, 1.f), Geometry::VertexFormat::Position,
                                  _sphereVao, _sphereIndexCount));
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

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            EX_TRY(begin({_position, _albedo, _normal, _uv}, depth));

            clearColor(0, 0, 0, 0);
            use(_geometryProgram);
            _geometryProgram.params.viewProjection = viewProjection;
            bindings.textures[0] = _checkerTexture;
            select(_meshVao);
            const float angle = _time * 0.35f;
            Sandbox::Scenes::QueueDeferredScene(_geometryQueue, _camera.getCameraPosition(), angle, -angle,
                                                {viewProjection, Math::Frustum::NearNO,
                                                 _stats.queue.frustumCulling, &_queueDebug});
            EX_TRY(drawQueue(_geometryProgram, _geometryQueue, _indexCount));

            clearColor(0, 0, 0, 0);
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            sample(_uv);
            bindings.textures = {_position, _albedo, _normal, _uv};
            EX_TRY(begin({_lighting}, depth, false, nullptr, 0, true));

            if (_settings.directional)
            {
                use(_directionalProgram);
                setCommon(_directionalProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            if (_settings.points)
            {
                select(_sphereVao);

                for (const auto& light : Sandbox::Scenes::DeferredLights(_time))
                {
                    const auto transform = viewProjection * light.volume;

                    clearAttachment(0, {}, extent, VK_IMAGE_ASPECT_STENCIL_BIT);

                    use(_stencilProgram);
                    _stencilProgram.params.transform = transform;
                    EX_TRY(indexed(_sphereIndexCount));

                    use(_pointProgram);
                    setCommon(_pointProgram);
                    _pointProgram.params.transform = transform;
                    _pointProgram.params.lightPosition = light.position;
                    _pointProgram.params.lightColor = light.color;
                    _pointProgram.params.intensity = light.intensity;
                    EX_TRY(indexed(_sphereIndexCount));
                }
            }

            end();
            sample(_lighting);
            EX_TRY(start(false));
            use(_presentProgram);
            bindings.textures[0] = _lighting;
            select(_screenVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Status drawGui() override
        {
            Sandbox::UI::DrawDeferredStencil(_settings, _camera);
            return {};
        }

      private:
        void setCommon(auto& program)
        {

            program.params.screenSize = glm::vec2(float(width()), float(height()));
            program.params.eyePosition = _camera.getCameraPosition();
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};

        Mesh _meshVao, _screenVao, _sphereVao;
        Texture* _checkerTexture{};

        Render::RenderQueue _geometryQueue;
        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        Sandbox::UI::DeferredLightingSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
