#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnPBRLightingData
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace LearnPBRLightingData

    class LearnOpenGLPBRLightingApp final : public RasterLesson
    {
      public:
        LearnOpenGLPBRLightingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float lightIntensity{};
            alignas(16) float metallic{};
            alignas(16) float roughness{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"PBRLighting.vert", "PBRLighting.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createSphere());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animateLight)
            {
                _time += deltaTime;
            }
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
            const auto light =
                _lightPosition + glm::vec3(_animateLight ? 3.0f * std::sin(_time * 0.7f) : 0.0f, 0.0f, 0.0f);

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightPosition = light;
            _program.params.lightIntensity = _lightIntensity;
            _program.params.albedo = _albedo;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _displayMode;
            select(_array);
            for (int row = 0; row < 7; ++row)
            {
                for (int column = 0; column < 7; ++column)
                {
                    const glm::vec3 position((column - 3) * 2.0f, (row - 3) * 2.0f, 0.0f);
                    auto model = glm::translate(glm::mat4(1.0f), position);
                    model = glm::scale(model, glm::vec3(0.80f));
                    _program.params.model = model;
                    _program.params.metallic = float(row) / 6.0f;
                    _program.params.roughness = std::max(float(column) / 6.0f, 0.05f);
                    EX_TRY(indexed(_indexCount));
                }
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 220.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: PBR Lighting");
            const char* modes[] = {"Final", "Diffuse", "Specular", "Metallic / roughness"};
            ImGui::Combo("View", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::ColorEdit3("Albedo (linear)", &_albedo.x);
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 1000.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 3.0f);
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -15.0f, 15.0f);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::TextUnformatted("Rows: metallic; columns: roughness.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createSphere()
        {

            constexpr int rings = 32;
            constexpr int segments = 48;
            constexpr float pi = 3.14159265359f;
            std::vector<LearnPBRLightingData::Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                for (int x = 0; x <= segments; ++x)
                {
                    const float theta = pi * float(y) / rings;
                    const float phi = 2.0f * pi * float(x) / segments;
                    const glm::vec3 normal(std::sin(theta) * std::cos(phi), std::cos(theta),
                                           std::sin(theta) * std::sin(phi));
                    vertices.push_back({normal, normal});
                }
            }
            for (int y = 0; y < rings; ++y)
            {
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * (segments + 1) + x);
                    const uint32_t b = a + segments + 1;
                    indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(LearnPBRLightingData::Vertex)));
            _array.indices = _indices;
            _array.attribute(0, 3, offsetof(LearnPBRLightingData::Vertex, position));
            _array.attribute(1, 3, offsetof(LearnPBRLightingData::Vertex, normal));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 22.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 6.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _array;

        glm::vec3 _albedo{0.5f, 0.035f, 0.02f};
        glm::vec3 _lightPosition{-5.0f, 6.0f, 10.0f};
        uint32_t _indexCount{};
        float _lightIntensity{350.0f};
        float _exposure{1.0f};
        float _time{};
        int _displayMode{};
        bool _animateLight{};
    };
} // namespace Eugenix::Vulkan::Tutorial
