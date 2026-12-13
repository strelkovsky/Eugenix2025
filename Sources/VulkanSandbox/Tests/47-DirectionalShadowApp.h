#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevDirectionalShadow47App final : public RasterLesson
    {
      public:
        OGLDevDirectionalShadow47App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"DirectionalShadow_depthProgram.vert", "DirectionalShadow_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) int pcf{};
            alignas(16) int showCoverage{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"DirectionalShadow_sceneProgram.vert", "DirectionalShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            int unused{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"DirectionalShadow_previewProgram.vert", "DirectionalShadow_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_ASSIGN(_shadowMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
                _angle += dt * 0.5f;
        }
        Result<> drawSample() override
        {

            const float az = glm::radians(_azimuth), el = glm::radians(_elevation);
            const glm::vec3 toLight = glm::normalize(
                glm::vec3(std::cos(el) * std::cos(az), std::sin(el), std::cos(el) * std::sin(az)));

            const auto lightVP = orthoNO(-_extent, _extent, -_extent, _extent, 0.1f, 35.0f) *
                                 glm::lookAt(toLight * 17.0f, glm::vec3(0), glm::vec3(0, 1, 0));
            const auto viewVP =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);
            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightVP;
            select(_meshVao);
            EX_TRY(drawScene(_depthProgram));
            end();
            sample(_shadowMap);

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            bindings.textures[0] = _shadowMap;
            if (_viewMode == 1)
            {
                bindings.textures[1] = _shadowMap;
                use(_previewProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                bindings.compareMask = 1;
                use(_sceneProgram);
                _sceneProgram.params.viewProjection = viewVP;
                _sceneProgram.params.lightViewProjection = lightVP;
                _sceneProgram.params.lightDirection = toLight;
                _sceneProgram.params.bias = _bias;
                _sceneProgram.params.pcf = _pcf;
                _sceneProgram.params.showCoverage = _coverage;
                select(_meshVao);
                EX_TRY(drawScene(_sceneProgram));
            }

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(415, 250), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 47: directional shadows");
            const char* views[] = {"Scene", "Shadow map depth"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::SliderFloat("Ortho half-size", &_extent, 2.0f, 15.0f, "%.1f");
            ImGui::SliderFloat("Light azimuth", &_azimuth, -180.0f, 180.0f, "%.0f deg");
            ImGui::SliderFloat("Light elevation", &_elevation, 10.0f, 85.0f, "%.0f deg");
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.01f, "%.4f");
            ImGui::Checkbox("PCF 3x3", &_pcf);
            ImGui::SameLine();
            ImGui::Checkbox("Show uncovered", &_coverage);
            ImGui::Checkbox("Animate object", &_animate);
            ImGui::Text("Shadow map: %d x %d", shadowSize, shadowSize);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(auto& program, const glm::mat4& model, const glm::vec3& color)
        {
            program.params.model = model;
            if constexpr (requires { program.params.tint; })
                program.params.tint = color;
            EX_TRY(indexed(_indexCount));
            return {};
        }
        Result<> drawScene(auto& program)
        {
            const auto transform = [](glm::vec3 p, glm::vec3 s, float angle = 0.0f)
            {
                auto m = glm::translate(glm::mat4(1), p);
                m = glm::rotate(m, angle, glm::vec3(0, 1, 0));
                return glm::scale(m, s);
            };
            EX_TRY(drawObject(program, transform({0, -1.15f, 0}, {9, 0.15f, 7}), {0.57f, 0.62f, 0.68f}));
            EX_TRY(drawObject(program, transform({-3.5f, 0.0f, -1.0f}, {0.6f, 1.0f, 0.6f}, _angle),
                              {0.88f, 0.38f, 0.14f}));
            EX_TRY(drawObject(program, transform({0.0f, -0.25f, 0.0f}, {0.75f, 0.75f, 0.75f}, 0.3f),
                              {0.18f, 0.51f, 0.83f}));
            EX_TRY(drawObject(program, transform({3.5f, -0.45f, -1.6f}, {0.5f, 0.55f, 0.5f}, 0.1f),
                              {0.42f, 0.74f, 0.30f}));
            EX_TRY(drawObject(program, transform({2.0f, -0.65f, 3.0f}, {0.3f, 0.35f, 0.3f}, 0.5f),
                              {0.74f, 0.40f, 0.72f}));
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
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                    vertices.push_back({corners[i], n, uvs[i]});
                indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_indexBuffer, upload(indices));
            EX_TRY(_meshVao.vertices(0, _vertexBuffer, sizeof(Vertex)));
            _meshVao.indices = _indexBuffer;
            _meshVao.attribute(0, 3, offsetof(Vertex, position));
            _meshVao.attribute(1, 3, offsetof(Vertex, normal));
            _meshVao.attribute(2, 2, offsetof(Vertex, uv));
            return {};
        }

        static constexpr int shadowSize = 256;
        Camera _camera{glm::vec3(7, 7, 13), glm::vec3(0, 1, 0), -118.0f, -25.0f, 4.0f, 0.12f};
        Texture* _shadowMap{};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};

        float _angle{}, _extent{7.0f}, _azimuth{130.0f}, _elevation{55.0f}, _bias{0.003f};
        int _viewMode{};
        bool _pcf{false}, _coverage{false}, _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
