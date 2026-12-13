#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLPointShadowsApp final : public RasterLesson
    {
      public:
        LearnOpenGLPointShadowsApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.geometryShader = true;
        }

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float farPlane{};
            alignas(16) float bias{};
            alignas(16) float pcfRadius{};
            alignas(16) float screenWidth{};
            alignas(16) int shadowsEnabled{};
            alignas(16) int usePCF{};
            alignas(16) int viewMode{};
            alignas(16) int marker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"PointShadows_sceneProgram.vert", "PointShadows_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) int face{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"PointShadows_previewProgram.vert", "PointShadows_previewProgram.frag"}};
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float farPlane{};
            alignas(16) glm::mat4 shadowMatrices[6]{};
        };
        Pass<DepthProgramParams> _depthProgram{{"PointShadows_depthProgram.vert",
                                                "PointShadows_depthProgram.frag",
                                                "PointShadows_depthProgram.geom"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());

            EX_ASSIGN(_depthCube, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 6));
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
                _lightPosition + glm::vec3(_animateLight ? 1.2f * std::cos(_time * 0.6f) : 0.0f, 0.0f,
                                           _animateLight ? 1.2f * std::sin(_time * 0.6f) : 0.0f);
            const std::array<glm::vec3, 6> directions = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> upVectors = {
                {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}}};
            const auto lightProjection = perspectiveNO(glm::radians(90.0f), 1.0f, nearPlane, farPlane);

            begin({}, _depthCube);

            use(_depthProgram);
            _depthProgram.params.lightPosition = lightPosition;
            _depthProgram.params.farPlane = farPlane;
            for (size_t face = 0; face < directions.size(); ++face)
            {
                const auto lightView =
                    glm::lookAt(lightPosition, lightPosition + directions[face], upVectors[face]);
                _depthProgram.params.shadowMatrices[face] = lightProjection * lightView;
            }
            select(_meshArray);
            EX_TRY(drawScene(_depthProgram));
            end();
            sample(_depthCube);

            clearColor(0.035f, 0.050f, 0.075f, 1.0f);
            start();

            bindings.textures[0] = _depthCube;
            if (_viewMode >= 3)
            {

                use(_previewProgram);

                _previewProgram.params.face = _viewMode - 3;
                select(_screenArray);
                EX_TRY(vertices(3));

                end();
                return {};
            }

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightPosition = lightPosition;

            _sceneProgram.params.farPlane = farPlane;
            _sceneProgram.params.bias = _bias;
            _sceneProgram.params.pcfRadius = _pcfRadius;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.shadowsEnabled = _shadows;
            _sceneProgram.params.usePCF = _pcf;
            _sceneProgram.params.viewMode = _viewMode;
            _sceneProgram.params.marker = false;
            select(_meshArray);
            EX_TRY(drawScene(_sceneProgram));
            EX_TRY(drawObject(_sceneProgram, lightPosition, {0.10f, 0.10f, 0.10f}, {1.0f, 0.8f, 0.3f}, 0.0f,
                              true));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 265.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Point Shadows");
            ImGui::PushItemWidth(200.0f);
            const char* views[] = {"Scene",    "Shadow visibility", "Split: hard | PCF",
                                   "Depth +X", "Depth -X",          "Depth +Y",
                                   "Depth -Y", "Depth +Z",          "Depth -Z"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Checkbox("Enable shadows", &_shadows);
            ImGui::Checkbox("PCF 20 samples", &_pcf);
            ImGui::SliderFloat("PCF radius", &_pcfRadius, 0.0f, 0.6f, "%.3f");
            ImGui::SliderFloat("Distance bias", &_bias, 0.0f, 0.20f, "%.3f");
            if (ImGui::SliderFloat3("Light position", &_lightPosition.x, -4.0f, 4.0f))
            {
                _animateLight = false;
            }
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::Text("Depth cubemap: %d x %d per face", shadowSize, shadowSize);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(auto& program, const glm::vec3& position, const glm::vec3& scale,
                            const glm::vec3& tint, float angle = 0.0f, bool marker = false)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            program.params.model = model;
            if constexpr (requires { program.params.tint; })
                program.params.tint = tint;
            if constexpr (requires { program.params.marker; })
                program.params.marker = marker;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawScene(auto& program)
        {
            EX_TRY(drawObject(program, {0.0f, -1.15f, 0.0f}, {5.0f, 0.15f, 5.0f}, {0.56f, 0.61f, 0.66f}));
            EX_TRY(drawObject(program, {0.0f, 1.2f, -4.8f}, {5.0f, 2.2f, 0.15f}, {0.48f, 0.55f, 0.63f}));
            EX_TRY(drawObject(program, {-1.9f, -0.15f, -1.1f}, {0.6f, 0.85f, 0.6f}, {0.84f, 0.35f, 0.12f},
                              0.3f));
            EX_TRY(
                drawObject(program, {1.8f, -0.35f, -1.3f}, {0.6f, 0.65f, 0.6f}, {0.15f, 0.48f, 0.8f}, -0.2f));
            EX_TRY(drawObject(program, {0.0f, -0.55f, 2.3f}, {0.45f, 0.45f, 0.45f}, {0.35f, 0.72f, 0.25f},
                              0.4f));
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
        static constexpr float nearPlane = 0.1f;
        static constexpr float farPlane = 18.0f;
        Camera _camera{
            glm::vec3(7.0f, 5.5f, 11.0f), glm::vec3(0.0f, 1.0f, 0.0f), -122.0f, -20.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture* _depthCube{};
        glm::vec3 _lightPosition{1.8f, 2.4f, 0.0f};
        uint32_t _indexCount{};
        float _bias{0.045f};
        float _pcfRadius{0.12f};
        float _time{};
        int _viewMode{};
        bool _shadows{true};
        bool _pcf{true};
        bool _animateLight{};
    };
} // namespace Eugenix::Vulkan::Tutorial
