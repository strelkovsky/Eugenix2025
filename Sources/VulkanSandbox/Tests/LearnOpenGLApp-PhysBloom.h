#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/UI/LearnOpenGL/Materials.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLPhysBloomApp final : public RasterLesson
    {
      public:
        LearnOpenGLPhysBloomApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _blurProgram.program.blend = Blend::Add;
        }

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
            {"PhysBloom_sceneProgram.vert", "PhysBloom_sceneProgram.frag"}};
        struct alignas(16) ExtractProgramParams
        {
            int unused{};
        };
        Pass<ExtractProgramParams> _extractProgram{
            {"PhysBloom_extractProgram.vert", "PhysBloom_extractProgram.frag"}};
        struct alignas(16) BlurProgramParams
        {
            alignas(16) float filterRadius{};
        };
        Pass<BlurProgramParams> _blurProgram{{"PhysBloom_blurProgram.vert", "PhysBloom_blurProgram.frag"}};
        struct alignas(16) CompositeProgramParams
        {
            alignas(16) float exposure{};
            alignas(16) float strength{};
            alignas(16) float screenWidth{};
            alignas(16) int enabled{};
            alignas(16) int splitView{};
            alignas(16) int displayMode{};
        };
        Pass<CompositeProgramParams> _compositeProgram{
            {"PhysBloom_compositeProgram.vert", "PhysBloom_compositeProgram.frag"}};
        Texture* _hdrColor{};
        std::array<Texture*, 5> _mipColor{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            auto size = extent;
            for (size_t i = 0; i < _mipColor.size(); ++i)
            {
                size.width = (size.width + 1) / 2;
                size.height = (size.height + 1) / 2;
                _mipWidths[i] = size.width;
                _mipHeights[i] = size.height;
                EX_ASSIGN(_mipColor[i], texture(size));
            }
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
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

            clearColor(0.005f, 0.008f, 0.015f, 1.0f);
            begin({_hdrColor}, depth);
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightIntensity = _settings.lightIntensity;
            select(_meshArray);
            EX_TRY(drawHDRScene(_sceneProgram, Sandbox::Scenes::BloomRoom(), _indexCount));
            end();
            sample(_hdrColor);

            select(_screenArray);
            use(_extractProgram);

            Texture* source = _hdrColor;
            for (size_t i = 0; i < _mipColor.size(); ++i)
            {
                begin({_mipColor[i]});

                bindings.textures[0] = source;
                EX_TRY(vertices(3));
                end();
                sample(_mipColor[i]);
                source = _mipColor[i];
            }

            use(_blurProgram);

            _blurProgram.params.filterRadius = _settings.filterRadius;
            for (int i = int(_mipColor.size()) - 2; i >= 0; --i)
            {
                begin({_mipColor[i]}, nullptr, true);

                bindings.textures[0] = _mipColor[i + 1];
                EX_TRY(vertices(3));
                end();
                sample(_mipColor[i]);
            }

            start(false);

            encodedOutput = true;

            bindings.textures[0] = _hdrColor;
            bindings.textures[1] = _mipColor[0];
            use(_compositeProgram);

            _compositeProgram.params.exposure = _settings.exposure;
            _compositeProgram.params.strength = _settings.strength;
            _compositeProgram.params.enabled = _settings.enabled;
            _compositeProgram.params.splitView = _settings.splitView;
            _compositeProgram.params.displayMode = _settings.displayMode;
            _compositeProgram.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawPhysBloom(_settings);
            return {};
        }

      private:
        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Mesh _meshArray;
        Mesh _screenArray;

        std::array<int, 5> _mipWidths{};
        std::array<int, 5> _mipHeights{};
        uint32_t _indexCount{};
        Sandbox::UI::PhysBloomSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
