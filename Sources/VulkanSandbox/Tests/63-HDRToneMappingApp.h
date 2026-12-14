#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/UI/OGLDev/PostProcessing.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevHDR63App final : public RasterLesson
    {
      public:
        OGLDevHDR63App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) float lightIntensity{};
            alignas(16) int emissive{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"HDRToneMapping_sceneProgram.vert", "HDRToneMapping_sceneProgram.frag"}};
        struct alignas(16) ToneProgramParams
        {
            alignas(16) int method{};
            alignas(16) float exposure{};
            alignas(16) int splitView{};
            alignas(16) int encodeSRGB{};
            alignas(16) float screenWidth{};
        };
        Pass<ToneProgramParams> _toneProgram{
            {"HDRToneMapping_toneProgram.vert", "HDRToneMapping_toneProgram.frag"}};
        struct alignas(16) TileProgramParams
        {
            int unused{};
        };
        Kernel<TileProgramParams> _tileProgram{"HDRToneMapping_tileProgram.comp"};
        struct alignas(16) AverageProgramParams
        {
            alignas(16) int tileCount{};
            alignas(16) int pixelCount{};
        };
        Kernel<AverageProgramParams> _averageProgram{"HDRToneMapping_averageProgram.comp"};
        Texture* _hdrColor{};
        Buffer* _tileSums{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            _hdrColor->nearest = true;
            _groupsX = (extent.width + 15) / 16;
            _groupsY = (extent.height + 15) / 16;
            EX_ASSIGN(_tileSums, targetBuffer(sizeof(float) * _groupsX * _groupsY));
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));

            const float initialAverage = 1.0f;

            EX_ASSIGN(_average, storage(sizeof(initialAverage), &initialAverage));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.015f, 0.020f, 0.035f, 1.0f);
            begin({_hdrColor}, depth);
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightIntensity = _settings.lightIntensity;
            select(_meshArray);
            EX_TRY(drawHDRScene(_sceneProgram, Sandbox::Scenes::HDRRoom(), _indexCount));

            end();
            sample(_hdrColor);
            bindings.textures[0] = _hdrColor;
            bindings.vertices = _tileSums;
            bindings.instances = _average;

            EX_TRY(run(_tileProgram, _groupsX, _groupsY));

            _averageProgram.params.tileCount = static_cast<int>(_groupsX * _groupsY);
            _averageProgram.params.pixelCount = width() * height();
            EX_TRY(run(_averageProgram, 1, 1));

            encodedOutput = true;

            start(false);
            use(_toneProgram);

            _toneProgram.params.method = _settings.method;
            _toneProgram.params.exposure = _settings.exposure;
            _toneProgram.params.splitView = _settings.splitView;
            _toneProgram.params.encodeSRGB = _settings.encodeSRGB;
            _toneProgram.params.screenWidth = float(width());
            select(_screenArray);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawHDRToneMapping(_settings);
            return {};
        }

      private:
        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Buffer* _average{};
        Mesh _meshArray;
        Mesh _screenArray;

        uint32_t _groupsX{};
        uint32_t _groupsY{};
        uint32_t _indexCount{};
        Sandbox::UI::HDRToneMappingSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
