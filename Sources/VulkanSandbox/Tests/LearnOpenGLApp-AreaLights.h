#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLAreaLightsApp final : public RasterLesson
    {
      public:
        LearnOpenGLAreaLightsApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightCenter{};
            alignas(16) glm::vec2 lightSize{};
            alignas(16) int drawLight{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 lightColor{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) float lightIntensity{};
            alignas(16) float roughness{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"AreaLights.vert", "AreaLights.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(loadTable(_matrix, "ltc1.bin"));
            EX_TRY(loadTable(_amplitude, "ltc2.bin"));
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
                return {};
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightCenter = _lightCenter;
            _program.params.lightSize = _lightSize;
            _program.params.lightColor = _lightColor;
            _program.params.albedo = _albedo;
            _program.params.lightIntensity = _intensity;
            _program.params.roughness = _roughness;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _mode;

            bindings.textures[0] = _matrix;
            bindings.textures[1] = _amplitude;
            select(_array);
            _program.params.drawLight = false;
            EX_TRY(vertices(6));
            _program.params.drawLight = true;
            EX_TRY(vertices(6));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 250), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Area Lights (LTC)");
            const char* modes[] = {"Diffuse + specular", "Diffuse", "Specular"};
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Roughness", &_roughness, 0.05f, 1.0f);
            ImGui::SliderFloat2("Light size", &_lightSize.x, 0.2f, 6.0f);
            ImGui::SliderFloat3("Light position", &_lightCenter.x, -5.0f, 5.0f);
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 20.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 3.0f);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> loadTable(Texture*& texture, const char* filename)
        {

            std::array<float, 64 * 64 * 4> data{};
            std::ifstream input(fs::path(TUTORIAL_ASSETS) / "LearnAreaLights" / filename, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(data.data()), sizeof(data)))
            {
                return fail(ErrorKind::Asset, "Cannot read LTC lookup table");
            }
            EX_ASSIGN(texture, pixels(64, 64, VK_FORMAT_R32G32B32A32_SFLOAT, data.data(), sizeof(data)));
            return {};
        }

        Camera _camera{glm::vec3(0, 5, 9), glm::vec3(0, 1, 0), -90.0f, -23.0f, 4.0f, 0.12f};

        Mesh _array;
        Texture* _matrix{};
        Texture* _amplitude{};
        glm::vec3 _lightCenter{0.0f, 3.0f, 0.0f};
        glm::vec2 _lightSize{3.5f, 2.0f};
        glm::vec3 _lightColor{1.0f, 0.8f, 0.6f};
        glm::vec3 _albedo{0.45f, 0.5f, 0.6f};
        float _roughness{0.4f};
        float _intensity{6.0f};
        float _exposure{1.0f};
        int _mode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
