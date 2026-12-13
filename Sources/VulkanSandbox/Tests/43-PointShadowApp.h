#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevPointShadow43App final : public RasterLesson
    {
      public:
        OGLDevPointShadow43App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ShadowProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightPosition{};
        };
        Pass<ShadowProgramParams> _shadowProgram{
            {"PointShadow_shadowProgram.vert", "PointShadow_shadowProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) float lightFar{};
            alignas(16) int shadows{};
            alignas(16) int marker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"PointShadow_sceneProgram.vert", "PointShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            alignas(16) int face{};
            alignas(16) float lightFar{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"PointShadow_previewProgram.vert", "PointShadow_previewProgram.frag"}};
        Texture* _z{};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_ASSIGN(_shadowCube, texture({shadowSize, shadowSize}, VK_FORMAT_R32_SFLOAT, 6));
            _shadowCube->nearest = true;
            EX_ASSIGN(_z, texture({shadowSize, shadowSize}, depthFormat));
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animateLight)
            {
                _time += dt;
                _lightPosition.x = 1.8f * std::cos(_time);
                _lightPosition.z = 1.8f * std::sin(_time);
            }
        }
        Result<> drawSample() override
        {

            const std::array<glm::vec3, 6> dirs = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> ups = {
                {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}}};
            const auto lightProjection = perspectiveNO(glm::radians(90.0f), 1.0f, 0.1f, lightFar);

            use(_shadowProgram);
            _shadowProgram.params.lightPosition = _lightPosition;
            select(_meshVao);
            for (int face = 0; face < 6; ++face)
            {
                clearColor(lightFar * 4.f, 0, 0, 0);
                begin({_shadowCube}, _z, false, nullptr, face);
                _shadowProgram.params.lightViewProjection =
                    lightProjection * glm::lookAt(_lightPosition, _lightPosition + dirs[face], ups[face]);
                EX_TRY(drawScene(_shadowProgram));
                end();
            }

            sample(_shadowCube);
            clearColor(0.035f, 0.05f, 0.075f, 1);
            start();
            bindings.textures[0] = _shadowCube;
            if (_viewMode > 0)
            {
                use(_previewProgram);
                _previewProgram.params.face = _viewMode - 1;
                _previewProgram.params.lightFar = lightFar;
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                const auto vp =
                    perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                    _camera.CalculateViewMatrix();
                use(_sceneProgram);
                _sceneProgram.params.viewProjection = vp;
                _sceneProgram.params.lightPosition = _lightPosition;
                _sceneProgram.params.lightFar = lightFar;
                _sceneProgram.params.bias = _bias;
                _sceneProgram.params.shadows = _shadows;
                _sceneProgram.params.marker = false;
                select(_meshVao);
                EX_TRY(drawScene(_sceneProgram));
                const auto marker = glm::scale(glm::translate(glm::mat4(1), _lightPosition), glm::vec3(0.1f));
                _sceneProgram.params.model = marker;
                _sceneProgram.params.marker = true;
                EX_TRY(indexed(_indexCount));
            }

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(395, 220), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 43: point light shadows");
            const char* views[] = {"Scene",      "Cubemap +X", "Cubemap -X", "Cubemap +Y",
                                   "Cubemap -Y", "Cubemap +Z", "Cubemap -Z"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Checkbox("Shadows", &_shadows);
            ImGui::Checkbox("Animate light", &_animateLight);
            if (ImGui::SliderFloat3("Light position", &_lightPosition.x, -4.0f, 4.0f))
                _animateLight = false;
            ImGui::SliderFloat("Distance bias", &_bias, 0.0f, 0.15f, "%.3f");
            ImGui::TextUnformatted("Cubemap: dark = near; white = far / empty.");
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
            EX_TRY(drawObject(program, transform({0, -1.15f, 0}, {5, 0.15f, 5}), {0.56f, 0.61f, 0.66f}));
            EX_TRY(drawObject(program, transform({0, 1.2f, -4.8f}, {5, 2.2f, 0.15f}), {0.48f, 0.55f, 0.63f}));
            EX_TRY(drawObject(program, transform({-1.9f, -0.15f, -1.1f}, {0.6f, 0.85f, 0.6f}, 0.3f),
                              {0.84f, 0.35f, 0.12f}));
            EX_TRY(drawObject(program, transform({1.8f, -0.35f, -1.3f}, {0.6f, 0.65f, 0.6f}, -0.2f),
                              {0.15f, 0.48f, 0.8f}));
            EX_TRY(drawObject(program, transform({0.0f, -0.55f, 2.3f}, {0.45f, 0.45f, 0.45f}, 0.4f),
                              {0.35f, 0.72f, 0.25f}));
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

        static constexpr int shadowSize = 512;
        static constexpr float lightFar = 18.0f;
        Camera _camera{glm::vec3(7, 5.5f, 11), glm::vec3(0, 1, 0), -122.0f, -20.0f, 4.0f, 0.12f};
        Texture* _shadowCube{};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};
        glm::vec3 _lightPosition{1.8f, 2.4f, 0};
        float _time{}, _bias{0.045f};
        int _viewMode{};
        bool _animateLight{true}, _shadows{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
