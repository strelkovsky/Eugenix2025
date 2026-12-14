#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Assets/PbrModel.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevPBR64App final : public RasterLesson
    {
      public:
        OGLDevPBR64App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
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
        Pass<ProgramParams> _program{{"PBRGLTF.vert", "PBRGLTF.frag"}};

      protected:
        Result<> prepareSample() override
        {
            auto model = Sandbox::Pbr::Load(Sandbox::Pbr::Asset::DamagedHelmet);
            if (!model)
                return fail(ErrorKind::Asset, model.error());
            _factors = model->factors;
            EX_TRY(uploadGeometry(model->mesh, Geometry::VertexFormat::Textured, _array, _indexCount));

            EX_ASSIGN(_baseColor, loadMaterialMap(model->baseColor));
            EX_ASSIGN(_metallicRoughness, loadMaterialMap(model->metallicRoughness));
            EX_ASSIGN(_normal, loadMaterialMap(model->normal));
            EX_ASSIGN(_occlusion, loadMaterialMap(model->occlusion));
            EX_ASSIGN(_emissive, loadMaterialMap(model->emissive));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
                _angle += deltaTime * 0.3f;
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};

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
            _program.params.metallicFactor = _factors.metallic * _metallicScale;
            _program.params.roughnessFactor = _factors.roughness * _roughnessScale;
            _program.params.lightIntensity = _lightIntensity;
            _program.params.environmentIntensity = _environmentIntensity;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _displayMode;
            _program.params.useNormalMap = _useNormalMap;
            bindings.textures[0] = _baseColor;
            bindings.textures[1] = _metallicRoughness;
            bindings.textures[2] = _normal;
            bindings.textures[3] = _occlusion;
            bindings.textures[4] = _emissive;

            select(_array);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 64: PBR and glTF");
            const char* modes[] = {"PBR", "Base color", "Metallic", "Roughness", "Occlusion", "World normal"};
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Metallic scale", &_metallicScale, 0.0f, 2.0f);
            ImGui::SliderFloat("Roughness scale", &_roughnessScale, 0.0f, 2.0f);
            ImGui::SliderFloat("Direct light", &_lightIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Environment", &_environmentIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 4.0f);
            ImGui::Checkbox("Normal map", &_useNormalMap);
            ImGui::Checkbox("Rotate", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 3.7f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _array;

        Texture *_baseColor{}, *_metallicRoughness{}, *_normal{}, *_occlusion{}, *_emissive{};
        Sandbox::Pbr::Factors _factors;
        uint32_t _indexCount{};
        float _metallicScale{1.0f}, _roughnessScale{1.0f};
        float _lightIntensity{2.0f}, _environmentIntensity{1.0f}, _exposure{1.0f};
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{true}, _rotate{false};
    };
} // namespace Eugenix::Vulkan::Tutorial
