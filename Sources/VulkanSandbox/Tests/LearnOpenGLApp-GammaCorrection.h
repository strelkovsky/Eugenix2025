#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLGammaCorrectionApp final : public RasterLesson
    {
      public:
        LearnOpenGLGammaCorrectionApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float lightIntensity{};
            alignas(16) float screenWidth{};
            alignas(16) int attenuationMode{};
            alignas(16) int viewMode{};
            alignas(16) int errorMode{};
            alignas(16) int unlit{};
        };
        Pass<ProgramParams> _program{{"GammaCorrection.vert", "GammaCorrection.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshArray, _indexCount));
            EX_TRY(createTextures());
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

            encodedOutput = true;

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;

            _program.params.screenWidth = float(width());
            _program.params.lightIntensity = _settings.lightIntensity;
            _program.params.attenuationMode = _settings.attenuationMode;
            _program.params.viewMode = _settings.viewMode;
            _program.params.errorMode = _settings.errorMode;
            bindings.textures[0] = _srgbTexture;
            bindings.textures[1] = _rawTexture;
            select(_meshArray);
            for (const auto& object : Sandbox::Scenes::GammaCorrection())
            {
                _program.params.model = object.model;
                _program.params.unlit = object.surface == Sandbox::Scenes::Surface::Emissive;
                EX_TRY(indexed(_indexCount));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawGammaCorrection(_settings);
            return {};
        }

      private:
        Result<> createTextures()
        {
            const auto floor = Sandbox::Patterns::GammaFloor();
            EX_ASSIGN(_srgbTexture, pixels(floor, VK_FORMAT_R8G8B8A8_SRGB, true));
            EX_ASSIGN(_rawTexture, pixels(floor, VK_FORMAT_R8G8B8A8_UNORM, true));
            _srgbTexture->repeat = _rawTexture->repeat = true;
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 4.5f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 4.0f, 0.12f};
        Mesh _meshArray;

        Texture* _srgbTexture{};
        Texture* _rawTexture{};
        uint32_t _indexCount{};
        Sandbox::UI::GammaCorrectionSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
