#pragma once
#include "Tutorials/RasterLesson.h"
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
            _program.params.lightIntensity = _lightIntensity;
            _program.params.attenuationMode = _attenuationMode;
            _program.params.viewMode = _viewMode;
            _program.params.errorMode = _errorMode;
            bindings.textures[0] = _srgbTexture;
            bindings.textures[1] = _rawTexture;
            select(_meshArray);
            EX_TRY(drawObject({0.0f, -0.05f, 0.0f}, {6.0f, 0.05f, 6.0f}, false));
            for (float x : {-3.0f, -1.0f, 1.0f, 3.0f})
            {
                EX_TRY(drawObject({x, 0.7f, 0.0f}, {0.07f, 0.07f, 0.07f}, true));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(485.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Gamma Correction");
            ImGui::PushItemWidth(220.0f);
            const char* views[] = {"Split: incorrect | correct", "Correct", "Incorrect", "Difference x3"};
            const char* errors[] = {"No decode or output encode", "No texture decode", "No output encoding",
                                    "Double output encoding"};
            const char* attenuation[] = {"1 / (1 + distance^2)", "1 / (1 + distance)"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Combo("Incorrect pipeline", &_errorMode, errors, IM_ARRAYSIZE(errors));
            ImGui::Combo("Attenuation", &_attenuationMode, attenuation, IM_ARRAYSIZE(attenuation));
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 3.0f, "%.2f");
            ImGui::TextUnformatted("Correct: sRGB decode -> linear light -> sRGB output.");
            ImGui::TextUnformatted("Linear 0.5 encodes to about 0.735 sRGB.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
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

        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, bool unlit)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _program.params.model = model;
            _program.params.unlit = unlit;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 4.5f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 4.0f, 0.12f};
        Mesh _meshArray;

        Texture* _srgbTexture{};
        Texture* _rawTexture{};
        uint32_t _indexCount{};
        float _lightIntensity{1.0f};
        int _attenuationMode{};
        int _viewMode{};
        int _errorMode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
