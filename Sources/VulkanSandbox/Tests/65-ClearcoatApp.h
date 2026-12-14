#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Assets/PbrModel.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevClearcoat65App final : public RasterLesson
    {
      public:
        OGLDevClearcoat65App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) float clearcoatFactor{};
            alignas(16) float clearcoatRoughness{};
            alignas(16) int useClearcoatNormal{};
            alignas(16) int splitView{};
            alignas(16) float screenWidth{};
            alignas(16) glm::vec4 baseColorFactor{};
            alignas(16) float metallicFactor{};
            alignas(16) float roughnessFactor{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float lightIntensity{};
            alignas(16) float environmentIntensity{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
            alignas(16) int useNormalMap{};
        };
        Pass<ProgramParams> _program{{"Clearcoat.vert", "Clearcoat.frag"}};

      protected:
        Result<> prepareSample() override
        {
            auto model = Sandbox::Pbr::Load(Sandbox::Pbr::Asset::ClearcoatWicker);
            if (!model)
                return fail(ErrorKind::Asset, model.error());
            _factors = model->factors;
            EX_TRY(uploadGeometry(model->mesh, Geometry::VertexFormat::Textured, _array, _indexCount));

            EX_ASSIGN(_baseColor, loadMaterialMap(model->baseColor));
            EX_ASSIGN(_metallicRoughness, loadMaterialMap(model->metallicRoughness));
            EX_ASSIGN(_normal, loadMaterialMap(model->normal));
            EX_ASSIGN(_clearcoatNormal, loadMaterialMap(model->clearcoatNormal));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
            {
                _angle += deltaTime * 0.3f;
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }

            encodedOutput = true;

            clearColor(0.055f, 0.065f, 0.085f, 1.0f);
            start();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            use(_program);
            _program.params.viewProjection = projection * _camera.CalculateViewMatrix();
            _program.params.model = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.baseColorFactor = _factors.baseColor;
            _program.params.metallicFactor = _factors.metallic;
            _program.params.roughnessFactor = _factors.roughness;
            _program.params.lightIntensity = _lightIntensity;
            _program.params.environmentIntensity = _environmentIntensity;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _displayMode;
            _program.params.useNormalMap = _useNormalMap;
            _program.params.clearcoatFactor = _coatEnabled ? _factors.clearcoat * _coatScale : 0.0f;
            _program.params.clearcoatRoughness = _factors.coatRoughness;
            _program.params.useClearcoatNormal = _useClearcoatNormal;
            _program.params.splitView = _splitView;
            _program.params.screenWidth = float(width());
            bindings.textures[0] = _baseColor;
            bindings.textures[1] = _metallicRoughness;
            bindings.textures[2] = _normal;
            bindings.textures[3] = _metallicRoughness;
            bindings.textures[4] = _clearcoatNormal;

            select(_array);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(425.0f, 340.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 65: Clearcoat");
            const char* modes[] = {"Coated material", "Base normal",  "Coat normal",
                                   "Coat weight",     "Coat Fresnel", "Coat light"};
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable clearcoat", &_coatEnabled);
            ImGui::Checkbox("Split: no coat | coat", &_splitView);
            ImGui::SliderFloat("Coat intensity", &_coatScale, 0.0f, 1.0f);
            ImGui::SliderFloat("Coat roughness", &_factors.coatRoughness, 0.0f, 1.0f);
            ImGui::SliderFloat("Direct light", &_lightIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Environment", &_environmentIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 4.0f);
            ImGui::Checkbox("Base normal map", &_useNormalMap);
            ImGui::Checkbox("Coat normal map", &_useClearcoatNormal);
            ImGui::Checkbox("Rotate", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.5f, 1.8f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _array;

        Texture *_baseColor{}, *_metallicRoughness{}, *_normal{}, *_clearcoatNormal{};
        Sandbox::Pbr::Factors _factors;
        uint32_t _indexCount{};
        float _lightIntensity{2.0f}, _environmentIntensity{1.0f}, _exposure{1.0f};
        float _coatScale{1.0f};
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{true};
        bool _useClearcoatNormal{true};
        bool _coatEnabled{true};
        bool _splitView{false};
        bool _rotate{false};
    };
} // namespace Eugenix::Vulkan::Tutorial
