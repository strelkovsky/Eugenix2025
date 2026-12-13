#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevCascadedShadow49App final : public RasterLesson
    {
      public:
        OGLDevCascadedShadow49App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"CascadedShadow_depthProgram.vert", "CascadedShadow_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 lightVP[4]{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) glm::vec2 splitDistances{};
            alignas(16) float farDistance{};
            alignas(16) float bias{};
            alignas(16) int pcf{};
            alignas(16) int singleMap{};
            alignas(16) int showCascades{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"CascadedShadow_sceneProgram.vert", "CascadedShadow_sceneProgram.frag"}};
        struct alignas(16) PreviewProgramParams
        {
            int unused{};
        };
        Pass<PreviewProgramParams> _previewProgram{
            {"CascadedShadow_previewProgram.vert", "CascadedShadow_previewProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            for (auto& shadow : _shadows)
                EX_ASSIGN(shadow, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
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

            const float aspect = float(width()) / float(height());
            const auto view = _camera.CalculateViewMatrix();
            const auto projection = perspectiveNO(glm::radians(fov), aspect, nearPlane, farPlane);
            const glm::vec3 toLight = glm::normalize(glm::vec3(-3, 7, 4));
            const auto lightView = glm::lookAt(toLight * 100.0f, glm::vec3(0), glm::vec3(0, 1, 0));
            const std::array<float, 4> ends = {nearPlane, _splitNear, _splitMiddle, farPlane};
            for (size_t i = 0; i < 3; ++i)
                _lightVP[i] = fitCascade(view, lightView, aspect, ends[i], ends[i + 1]);
            _lightVP[3] = fitCascade(view, lightView, aspect, nearPlane, farPlane);

            use(_depthProgram);
            select(_meshVao);
            for (size_t i = 0; i < _shadows.size(); ++i)
            {
                begin({}, _shadows[i]);
                _depthProgram.params.lightViewProjection = _lightVP[i];
                EX_TRY(drawScene(_depthProgram));
                end();
                sample(_shadows[i]);
            }

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            for (int i = 0; i < 4; ++i)
                bindings.textures[i] = _shadows[i];
            if (_viewMode >= 3)
            {
                bindings.textures[4] = _shadows[_viewMode - 3];
                use(_previewProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            else
            {
                bindings.compareMask = 15;
                use(_sceneProgram);
                _sceneProgram.params.view = view;
                _sceneProgram.params.projection = projection;

                for (int i = 0; i < 4; ++i)
                    _sceneProgram.params.lightVP[i] = _lightVP[i];
                _sceneProgram.params.lightDirection = toLight;
                _sceneProgram.params.splitDistances = glm::vec2(_splitNear, _splitMiddle);
                _sceneProgram.params.farDistance = farPlane;
                _sceneProgram.params.bias = _bias;
                _sceneProgram.params.pcf = _pcf;
                _sceneProgram.params.singleMap = _viewMode == 1;
                _sceneProgram.params.showCascades = _viewMode == 2;
                select(_meshVao);
                EX_TRY(drawScene(_sceneProgram));
            }

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(415, 240), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 49: cascaded shadows");
            const char* modes[] = {"Cascades",     "Single map", "Cascade colors", "Near depth",
                                   "Middle depth", "Far depth",  "Single depth"};
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Near split", &_splitNear, 5.0f, 15.0f, "%.1f");
            ImGui::SliderFloat("Middle split", &_splitMiddle, 16.0f, 35.0f, "%.1f");
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.01f, "%.4f");
            ImGui::Checkbox("PCF 3x3", &_pcf);
            ImGui::SameLine();
            ImGui::Checkbox("Animate object", &_animate);
            ImGui::Text("Ranges: %.1f / %.1f / %.1f", _splitNear, _splitMiddle, farPlane);
            ImGui::TextUnformatted("Cascade colors: near red, middle green, far blue.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        glm::mat4 fitCascade(const glm::mat4& view, const glm::mat4& lightView, float aspect, float splitNear,
                             float splitFar) const
        {
            const auto sliceProjection = perspectiveNO(glm::radians(fov), aspect, splitNear, splitFar);
            const auto inverseViewProjection = glm::inverse(sliceProjection * view);
            glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
            for (int z = -1; z <= 1; z += 2)
                for (int y = -1; y <= 1; y += 2)
                    for (int x = -1; x <= 1; x += 2)
                    {
                        glm::vec4 corner =
                            inverseViewProjection * glm::vec4(float(x), float(y), float(z), 1.0f);
                        corner /= corner.w;
                        const glm::vec3 p = glm::vec3(lightView * corner);
                        lo = glm::min(lo, p);
                        hi = glm::max(hi, p);
                    }

            const glm::vec2 pad = (glm::vec2(hi) - glm::vec2(lo)) * 0.03f + glm::vec2(0.05f);
            constexpr float casterPadding = 30.0f;
            return orthoNO(lo.x - pad.x, hi.x + pad.x, lo.y - pad.y, hi.y + pad.y, -hi.z - casterPadding,
                           -lo.z + casterPadding) *
                   lightView;
        }
        Result<> drawObject(auto& program, const glm::vec3& position, const glm::vec3& scale, float angle,
                            const glm::vec3& tint)
        {
            auto m = glm::translate(glm::mat4(1), position);
            m = glm::rotate(m, angle, glm::vec3(0, 1, 0));
            m = glm::scale(m, scale);
            program.params.model = m;
            if constexpr (requires { program.params.tint; })
                program.params.tint = tint;
            EX_TRY(indexed(_indexCount));
            return {};
        }
        Result<> drawScene(auto& program)
        {
            EX_TRY(drawObject(program, {0, -1.15f, -18}, {10, 0.15f, 37}, 0, {0.57f, 0.62f, 0.68f}));
            EX_TRY(
                drawObject(program, {-2.0f, -0.05f, 6}, {0.6f, 0.95f, 0.6f}, _angle, {0.9f, 0.38f, 0.16f}));
            EX_TRY(drawObject(program, {2.0f, -0.2f, 1}, {0.65f, 0.8f, 0.65f}, 0.3f, {0.25f, 0.57f, 0.87f}));
            EX_TRY(drawObject(program, {-2.0f, -0.1f, -6}, {0.7f, 0.9f, 0.7f}, 0.2f, {0.38f, 0.78f, 0.25f}));
            EX_TRY(
                drawObject(program, {2.0f, -0.15f, -15}, {0.7f, 0.85f, 0.7f}, 0.6f, {0.85f, 0.47f, 0.18f}));
            EX_TRY(drawObject(program, {-2.0f, 0.0f, -26}, {0.9f, 1.0f, 0.9f}, 0.2f, {0.28f, 0.62f, 0.85f}));
            EX_TRY(drawObject(program, {2.0f, 0.2f, -38}, {1.0f, 1.2f, 1.0f}, 0.4f, {0.62f, 0.4f, 0.82f}));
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
        static constexpr float fov = 45.0f, nearPlane = 0.1f, farPlane = 55.0f;
        Camera _camera{glm::vec3(0, 5.5f, 14), glm::vec3(0, 1, 0), -90.0f, -16.0f, 5.0f, 0.12f};
        std::array<Texture*, 4> _shadows{};
        std::array<glm::mat4, 4> _lightVP{};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _meshVao, _screenVao;

        uint32_t _indexCount{};
        float _angle{}, _splitNear{10.0f}, _splitMiddle{24.0f}, _bias{0.0015f};
        int _viewMode{};
        bool _pcf{false}, _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
