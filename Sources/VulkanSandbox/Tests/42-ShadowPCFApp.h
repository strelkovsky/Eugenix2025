#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevPCF42App final : public RasterLesson
    {
      public:
        OGLDevPCF42App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ShadowPCF_depthProgram.vert", "ShadowPCF_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 lightViewProjection{};
            alignas(16) glm::vec3 lightDirection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float bias{};
            alignas(16) float radius{};
            alignas(16) int mode{};
            alignas(16) float screenWidth{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ShadowPCF_sceneProgram.vert", "ShadowPCF_sceneProgram.frag"}};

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
                _time += dt;
        }
        Result<> drawSample() override
        {

            const glm::vec3 toLight = glm::normalize(glm::vec3(-3.0f, 7.0f, 4.0f));
            const auto lightViewProjection =
                orthoNO(-6.5f, 6.5f, -6.5f, 6.5f, 0.1f, 25.0f) *
                glm::lookAt(toLight * 12.0f, glm::vec3(0, 0, 0), glm::vec3(0, 1, 0));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _shadowMap);
            use(_depthProgram);
            _depthProgram.params.lightViewProjection = lightViewProjection;
            select(_meshVao);
            EX_TRY(drawScene(_depthProgram));
            end();
            sample(_shadowMap);

            clearColor(0.045f, 0.065f, 0.095f, 1);
            start();
            bindings.compareMask = 1;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightViewProjection = lightViewProjection;
            _sceneProgram.params.lightDirection = toLight;
            _sceneProgram.params.screenWidth = float(width());
            _sceneProgram.params.mode = _mode;
            _sceneProgram.params.bias = _bias;
            _sceneProgram.params.radius = _radius;
            bindings.textures[0] = _shadowMap;
            select(_meshVao);
            EX_TRY(drawScene(_sceneProgram));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(360, 190), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 42: shadow PCF");
            const char* modes[] = {"Split: hard | PCF", "Hard shadow", "PCF 3x3"};
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("PCF radius (texels)", &_radius, 0.0f, 4.0f);
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.01f, "%.4f");
            ImGui::Checkbox("Animate object", &_animate);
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
            const auto transform = [](glm::vec3 position, glm::vec3 scale, float angle)
            {
                auto m = glm::translate(glm::mat4(1), position);
                m = glm::rotate(m, angle, glm::vec3(0, 1, 0));
                return glm::scale(m, scale);
            };
            EX_TRY(drawObject(program, transform({0, -1.15f, 0}, {5.0f, 0.15f, 5.0f}, 0),
                              {0.56f, 0.61f, 0.68f}));
            EX_TRY(drawObject(program, transform({-0.8f, 0.1f, 0}, {0.7f, 1.1f, 0.7f}, _time * 0.5f),
                              {0.82f, 0.38f, 0.15f}));
            EX_TRY(drawObject(program, transform({1.6f, -0.45f, -1.5f}, {0.48f, 0.55f, 0.48f}, 0.35f),
                              {0.16f, 0.50f, 0.78f}));
            EX_TRY(drawObject(program, transform({0.8f, -0.65f, 1.8f}, {0.32f, 0.35f, 0.32f}, 0.1f),
                              {0.44f, 0.72f, 0.32f}));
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
        Camera _camera{glm::vec3(5, 5, 9), glm::vec3(0, 1, 0), -119.0f, -25.0f, 4.0f, 0.12f};
        Texture* _shadowMap{};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _meshVao;

        uint32_t _indexCount{};
        float _time{}, _bias{0.0040f}, _radius{1.0f};
        int _mode{};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
