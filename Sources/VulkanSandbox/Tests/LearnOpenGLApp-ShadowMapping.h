#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLShadowMappingApp final : public RasterLesson
    {
      public:
        LearnOpenGLShadowMappingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ShadowMapping_depthProgram.vert", "ShadowMapping_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float depthBias{};
            alignas(16) float pcfRadius{};
            alignas(16) float screenWidth{};
            alignas(16) int slopeBias{};
            alignas(16) int usePCF{};
            alignas(16) int viewMode{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ShadowMapping_sceneProgram.vert", "ShadowMapping_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) float previewMin{};
            alignas(16) float previewMax{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"ShadowMapping_previewProgram.vert", "ShadowMapping_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());

            EX_ASSIGN(_shadowMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            const float azimuth = glm::radians(_lightAzimuth);
            const float elevation = glm::radians(_lightElevation);
            const glm::vec3 toLight =
                glm::normalize(glm::vec3(std::cos(elevation) * std::cos(azimuth), std::sin(elevation),
                                         std::cos(elevation) * std::sin(azimuth)));
            const auto lightViewProjection =
                orthoNO(-_extent, _extent, -_extent, _extent, 0.1f, 35.0f) *
                glm::lookAt(toLight * 15.0f, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);

            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightViewProjection;
            select(_meshArray);
            EX_TRY(drawFloor(_depthProgram));
            if (_frontFaceCulling)
            {

                _depthProgram.program.cull = VK_CULL_MODE_FRONT_BIT;
            }
            EX_TRY(drawCubes(_depthProgram));
            end();
            sample(_shadowMap);
            if (_frontFaceCulling)
            {
                _depthProgram.program.cull = VK_CULL_MODE_NONE;
            }

            clearColor(0.035f, 0.050f, 0.075f, 1.0f);
            start();
            if (_viewMode == 4)
            {

                bindings.textures[1] = _shadowMap;

                use(_previewProgram);

                _previewProgram.params.previewMin = _previewMin;
                _previewProgram.params.previewMax = _previewMax;
                select(_screenArray);
                EX_TRY(vertices(3));

                end();
                return {};
            }

            bindings.textures[0] = _shadowMap;
            bindings.compareMask = 1;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightViewProjection = lightViewProjection;
            _sceneProgram.params.lightDirection = toLight;

            _sceneProgram.params.depthBias = _bias;
            _sceneProgram.params.slopeBias = _slopeBias;
            _sceneProgram.params.pcfRadius = _pcfRadius;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.usePCF = _pcf;
            _sceneProgram.params.viewMode = _viewMode;
            select(_meshArray);
            EX_TRY(drawFloor(_sceneProgram));
            EX_TRY(drawCubes(_sceneProgram));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(460.0f, 350.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Shadow Mapping");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] = {"Scene", "Shadow visibility", "Light frustum coverage",
                                   "Split: hard | PCF", "Light depth map"};
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            if (_viewMode == 4)
            {
                ImGui::SliderFloat("Preview min", &_previewMin, 0.0f, 0.99f, "%.2f");
                ImGui::SliderFloat("Preview max", &_previewMax, 0.01f, 1.0f, "%.2f");
                _previewMax = std::max(_previewMax, _previewMin + 0.01f);
            }
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.02f, "%.4f");
            ImGui::Checkbox("Slope-scaled bias", &_slopeBias);
            ImGui::Checkbox("PCF 3x3", &_pcf);
            ImGui::SliderFloat("PCF radius (texels)", &_pcfRadius, 0.0f, 3.0f, "%.1f");
            ImGui::Checkbox("Front-face cull (cubes)", &_frontFaceCulling);
            ImGui::SliderFloat("Light frustum half-size", &_extent, 2.0f, 12.0f, "%.1f");
            ImGui::SliderFloat("Light azimuth", &_lightAzimuth, -180.0f, 180.0f, "%.0f deg");
            ImGui::SliderFloat("Light elevation", &_lightElevation, 10.0f, 85.0f, "%.0f deg");
            ImGui::Checkbox("Animate cube", &_animate);
            ImGui::Text("Shadow map: %d x %d", shadowSize, shadowSize);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(auto& program, const glm::vec3& position, const glm::vec3& scale,
                            const glm::vec3& tint, float angle = 0.0f)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            program.params.model = model;
            if constexpr (requires { program.params.tint; })
                program.params.tint = tint;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawFloor(auto& program)
        {
            EX_TRY(drawObject(program, {0.0f, -1.1f, 0.0f}, {6.0f, 0.1f, 6.0f}, {0.62f, 0.59f, 0.52f}));
            return {};
        }

        Result<> drawCubes(auto& program)
        {
            EX_TRY(drawObject(program, {-1.7f, -0.25f, 0.0f}, {0.65f, 0.75f, 0.65f}, {0.80f, 0.32f, 0.12f},
                              _angle));
            EX_TRY(
                drawObject(program, {0.6f, -0.4f, -1.5f}, {0.6f, 0.6f, 0.6f}, {0.14f, 0.48f, 0.80f}, 0.4f));
            EX_TRY(drawObject(program, {1.5f, -0.5f, 1.5f}, {0.5f, 0.5f, 0.5f}, {0.25f, 0.73f, 0.38f}, 0.2f));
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

        static constexpr int shadowSize = 512;
        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture* _shadowMap{};

        uint32_t _indexCount{};
        float _bias{0.0015f};
        float _pcfRadius{1.0f};
        float _extent{6.0f};
        float _lightAzimuth{130.0f};
        float _lightElevation{50.0f};
        float _angle{};
        float _previewMin{0.2f};
        float _previewMax{0.7f};
        int _viewMode{};
        bool _slopeBias{true};
        bool _pcf{true};
        bool _frontFaceCulling{};
        bool _animate{};
    };
} // namespace Eugenix::Vulkan::Tutorial
