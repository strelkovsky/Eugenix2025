#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLAdvancedLightingApp final : public RasterLesson
    {
      public:
        LearnOpenGLAdvancedLightingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float phongExponent{};
            alignas(16) float blinnMultiplier{};
            alignas(16) float specularStrength{};
            alignas(16) float screenWidth{};
            alignas(16) int viewMode{};
            alignas(16) int specularOnly{};
            alignas(16) int showPattern{};
            alignas(16) int unlit{};
        };
        Pass<ProgramParams> _program{{"AdvancedLighting.vert", "AdvancedLighting.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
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
            const glm::vec3 lightPosition =
                _lightPosition + glm::vec3(_animateLight ? 1.6f * std::sin(_time * 0.6f) : 0.0f, 0.0f, 0.0f);
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightPosition = lightPosition;
            _program.params.phongExponent = _phongExponent;
            _program.params.blinnMultiplier = _blinnMultiplier;
            _program.params.specularStrength = _specularStrength;
            _program.params.screenWidth = float(width());
            _program.params.viewMode = _viewMode;
            _program.params.specularOnly = _specularOnly;
            _program.params.showPattern = _showPattern;
            select(_meshArray);

            EX_TRY(drawObject({0.0f, -0.05f, 0.0f}, {6.0f, 0.05f, 6.0f}, false));
            EX_TRY(drawObject(lightPosition, {0.075f, 0.075f, 0.075f}, true));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(455.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Advanced Lighting");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] = {"Split: Phong | Blinn-Phong", "Phong", "Blinn-Phong",
                                   "Specular difference", "Phong cutoff"};
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Phong exponent", &_phongExponent, 1.0f, 64.0f, "%.1f");
            ImGui::SliderFloat("Blinn exponent multiplier", &_blinnMultiplier, 1.0f, 8.0f, "%.1f");
            ImGui::SliderFloat("Specular strength", &_specularStrength, 0.0f, 3.0f, "%.2f");
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -5.0f, 5.0f);
            _lightPosition.y = std::max(_lightPosition.y, 0.1f);
            ImGui::Checkbox("Specular only", &_specularOnly);
            ImGui::Checkbox("Floor pattern", &_showPattern);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::Text("Blinn exponent: %.1f", _phongExponent * _blinnMultiplier);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, bool unlit)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _program.params.model = model;
            _program.params.unlit = unlit;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> createGeometry()
        {

            using Vertex = SceneVertex;
            const std::array<glm::vec3, 6> normals = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> tangents = {
                {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}}};
            const std::array<glm::vec2, 4> uvs = {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face];
                const auto u = tangents[face];
                const auto v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                {
                    vertices.push_back({corners[i], n, uvs[i]});
                }
                indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_meshArray.vertices(0, _vertices, sizeof(Vertex)));
            _meshArray.indices = _indices;
            _meshArray.attribute(0, 3, offsetof(Vertex, position));
            _meshArray.attribute(1, 3, offsetof(Vertex, normal));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 3.4f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -26.0f, 3.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;

        glm::vec3 _lightPosition{0.0f, 1.5f, 0.0f};
        uint32_t _indexCount{};
        float _phongExponent{4.0f};
        float _blinnMultiplier{4.0f};
        float _specularStrength{0.6f};
        float _time{};
        int _viewMode{};
        bool _specularOnly{};
        bool _showPattern{true};
        bool _animateLight{};
    };
} // namespace Eugenix::Vulkan::Tutorial
