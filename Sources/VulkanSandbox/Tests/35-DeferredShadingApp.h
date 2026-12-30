#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevDeferred35App final : public RasterLesson
    {
      public:
        OGLDevDeferred35App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryProgramParams> _geometryProgram{
            {"DeferredShading_geometryProgram.vert", "DeferredShading_geometryProgram.frag"}};
        struct alignas(16) DisplayProgramParams
        {
            alignas(16) int viewMode{};
        };
        Pass<DisplayProgramParams> _displayProgram{
            {"DeferredShading_displayProgram.vert", "DeferredShading_displayProgram.frag"}};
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
            for (auto target : {_position, _normal, _albedo, _uv})
                target->nearest = true;
            return {};
        }

      protected:
        Status prepareSample() override
        {

            EX_TRY(uploadGeometry(Sandbox::Scenes::DeferredCube().data, Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            EX_ASSIGN(_checkerTexture, pixels(Sandbox::Patterns::DeferredChecker(), VK_FORMAT_R8G8B8A8_UNORM));
            _checkerTexture->repeat = true;
            return {};
        }

        void update(float deltaTime) override
        {
            moveCamera(_camera, deltaTime);
            if (_settings.rotate)
                _angle += deltaTime * 0.45f;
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

            Sandbox::Scenes::QueueDeferredScene(_geometryQueue, _camera.getCameraPosition(),
                                                _angle, -_angle * 0.7f,
                                                {viewProjection, Math::Frustum::NearNO,
                                                 _stats.queue.frustumCulling, &_queueDebug});
            EX_TRY(drawQueue(_geometryProgram, _geometryQueue, _indexCount));

            clearColor(0.055f, 0.07f, 0.10f, 1.0f);

            use(_displayProgram);

            _queueDebug.fourViews = _settings.viewMode == 0;
            _displayProgram.params.viewMode = _settings.viewMode;
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            sample(_uv);
            bindings.textures = {_position, _albedo, _normal, _uv};
            EX_TRY(start(false));
            select(_screenVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Status drawGui() override
        {
            for (int key = 0; key < 5; ++key)
                if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1 + key), false))
                    _settings.viewMode = key;

            Sandbox::UI::DrawDeferredShading(_settings);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};

        Mesh _meshVao, _screenVao;
        Texture* _checkerTexture{};

        Render::RenderQueue _geometryQueue;
        uint32_t _indexCount{};
        float _angle{0.35f};
        Sandbox::UI::DeferredShadingSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
