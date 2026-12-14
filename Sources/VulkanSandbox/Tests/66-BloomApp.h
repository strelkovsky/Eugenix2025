#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/UI/OGLDev/PostProcessing.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevBloom66App final : public RasterLesson
    {
      public:
        OGLDevBloom66App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) float lightIntensity{};
            alignas(16) int emissive{};
        };
        Pass<SceneProgramParams> _sceneProgram{{"Bloom_sceneProgram.vert", "Bloom_sceneProgram.frag"}};
        struct alignas(16) ExtractProgramParams
        {
            alignas(16) float threshold{};
        };
        Pass<ExtractProgramParams> _extractProgram{
            {"Bloom_extractProgram.vert", "Bloom_extractProgram.frag"}};
        struct alignas(16) BlurProgramParams
        {
            alignas(16) glm::vec2 direction{};
        };
        Pass<BlurProgramParams> _blurProgram{{"Bloom_blurProgram.vert", "Bloom_blurProgram.frag"}};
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
            {"Bloom_compositeProgram.vert", "Bloom_compositeProgram.frag"}};
        Texture* _hdrColor{};
        Texture* _brightColor{};
        std::array<Texture*, 2> _blurColor{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            _bloomWidth = (width() + 1) / 2;
            _bloomHeight = (height() + 1) / 2;
            VkExtent2D size{uint32_t(_bloomWidth), uint32_t(_bloomHeight)};
            EX_ASSIGN(_brightColor, texture(size));
            for (auto& t : _blurColor)
                EX_ASSIGN(t, texture(size));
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
            begin({_brightColor});
            bindings.textures[0] = _hdrColor;
            use(_extractProgram);

            _extractProgram.params.threshold = _settings.threshold;
            EX_TRY(vertices(3));
            end();
            sample(_brightColor);

            Texture* source = _brightColor;
            use(_blurProgram);

            for (int i = 0; i < _settings.iterations; ++i)
            {
                begin({_blurColor[0]});
                bindings.textures[0] = source;
                _blurProgram.params.direction = glm::vec2(1.0f, 0.0f);
                EX_TRY(vertices(3));
                end();
                sample(_blurColor[0]);

                begin({_blurColor[1]});
                bindings.textures[0] = _blurColor[0];
                _blurProgram.params.direction = glm::vec2(0.0f, 1.0f);
                EX_TRY(vertices(3));
                end();
                sample(_blurColor[1]);
                source = _blurColor[1];
            }

            start(false);

            encodedOutput = true;

            bindings.textures[0] = _hdrColor;
            bindings.textures[1] = _brightColor;
            bindings.textures[2] = source;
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
            Sandbox::UI::DrawBloom(_settings);
            return {};
        }

      private:
        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Mesh _meshArray;
        Mesh _screenArray;

        int _bloomWidth{};
        int _bloomHeight{};
        uint32_t _indexCount{};
        Sandbox::UI::BloomSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
