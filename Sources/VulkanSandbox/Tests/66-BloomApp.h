#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevBloom66App final : public RasterLesson
    {
      public:
        OGLDevBloom66App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) float lightIntensity{};
            alignas(16) int emissive{};
        };
        Pass<SceneProgramParams> _sceneProgram{{"Bloom_sceneProgram.vert", "Bloom_sceneProgram.frag"}};
        struct alignas(16) ExtractProgramParams
        {
            alignas(16) float threshold{};
        };
        Pass<ExtractProgramParams> _extractProgram{
            {"Bloom_extractProgram.vert", "Bloom_extractProgram.frag"}};
        struct alignas(16) BlurProgramParams
        {
            alignas(16) glm::vec2 direction{};
        };
        Pass<BlurProgramParams> _blurProgram{{"Bloom_blurProgram.vert", "Bloom_blurProgram.frag"}};
        struct alignas(16) CompositeProgramParams
        {
            alignas(16) float exposure{};
            alignas(16) float strength{};
            alignas(16) float screenWidth{};
            alignas(16) int enabled{};
            alignas(16) int splitView{};
            alignas(16) int displayMode{};
        };
        Pass<CompositeProgramParams> _compositeProgram{
            {"Bloom_compositeProgram.vert", "Bloom_compositeProgram.frag"}};
        Texture* _hdrColor{};
        Texture* _brightColor{};
        std::array<Texture*, 2> _blurColor{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            _bloomWidth = (width() + 1) / 2;
            _bloomHeight = (height() + 1) / 2;
            VkExtent2D size{uint32_t(_bloomWidth), uint32_t(_bloomHeight)};
            EX_ASSIGN(_brightColor, texture(size));
            for (auto& t : _blurColor)
                EX_ASSIGN(t, texture(size));
            return {};
        }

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

            clearColor(0.005f, 0.008f, 0.015f, 1.0f);
            begin({_hdrColor}, depth);
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightIntensity = _lightIntensity;
            select(_meshArray);
            EX_TRY(drawScene());
            end();
            sample(_hdrColor);

            select(_screenArray);
            begin({_brightColor});
            bindings.textures[0] = _hdrColor;
            use(_extractProgram);

            _extractProgram.params.threshold = _threshold;
            EX_TRY(vertices(3));
            end();
            sample(_brightColor);

            Texture* source = _brightColor;
            use(_blurProgram);

            for (int i = 0; i < _iterations; ++i)
            {
                begin({_blurColor[0]});
                bindings.textures[0] = source;
                _blurProgram.params.direction = glm::vec2(1.0f, 0.0f);
                EX_TRY(vertices(3));
                end();
                sample(_blurColor[0]);

                begin({_blurColor[1]});
                bindings.textures[0] = _blurColor[0];
                _blurProgram.params.direction = glm::vec2(0.0f, 1.0f);
                EX_TRY(vertices(3));
                end();
                sample(_blurColor[1]);
                source = _blurColor[1];
            }

            start(false);

            encodedOutput = true;

            bindings.textures[0] = _hdrColor;
            bindings.textures[1] = _brightColor;
            bindings.textures[2] = source;
            use(_compositeProgram);

            _compositeProgram.params.exposure = _exposure;
            _compositeProgram.params.strength = _strength;
            _compositeProgram.params.enabled = _enabled;
            _compositeProgram.params.splitView = _splitView;
            _compositeProgram.params.displayMode = _displayMode;
            _compositeProgram.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 265.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 66: Bloom");
            const char* modes[] = {"Composite", "HDR scene", "Bright pass", "Blurred bloom"};
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable bloom", &_enabled);
            ImGui::Checkbox("Split: no bloom | bloom", &_splitView);
            ImGui::SliderFloat("Threshold", &_threshold, 0.0f, 20.0f, "%.2f");
            ImGui::SliderFloat("Bloom strength", &_strength, 0.0f, 3.0f, "%.2f");
            ImGui::SliderInt("Blur pairs", &_iterations, 0, 8);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 3.0f, "%.2f");
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 60.0f, "%.1f");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, const glm::vec3& color,
                            bool emissive)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _sceneProgram.params.model = model;
            _sceneProgram.params.albedo = color;
            _sceneProgram.params.emissive = emissive;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawScene()
        {
            EX_TRY(drawObject({0.0f, -1.15f, 0.0f}, {5.0f, 0.15f, 5.0f}, {0.35f, 0.35f, 0.35f}, false));
            EX_TRY(drawObject({0.0f, 1.2f, -4.8f}, {5.0f, 2.2f, 0.15f}, {0.32f, 0.32f, 0.32f}, false));
            EX_TRY(drawObject({-4.8f, 1.2f, 0.0f}, {0.15f, 2.2f, 5.0f}, {0.32f, 0.32f, 0.32f}, false));
            EX_TRY(drawObject({-1.3f, -0.25f, -1.0f}, {0.7f, 0.75f, 0.7f}, {0.60f, 0.26f, 0.10f}, false));
            EX_TRY(drawObject({1.2f, -0.45f, 0.2f}, {0.55f, 0.55f, 0.55f}, {0.12f, 0.32f, 0.65f}, false));
            EX_TRY(drawObject({-2.2f, 1.5f, 1.4f}, {0.22f, 0.22f, 0.22f}, {1.0f, 0.35f, 0.18f}, true));
            EX_TRY(drawObject({2.2f, 1.7f, -1.5f}, {0.22f, 0.22f, 0.22f}, {0.18f, 0.40f, 1.0f}, true));
            EX_TRY(drawObject({0.0f, 3.2f, 0.0f}, {0.22f, 0.22f, 0.22f}, {1.0f, 0.90f, 0.68f}, true));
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

        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;
        Mesh _screenArray;

        int _bloomWidth{};
        int _bloomHeight{};
        uint32_t _indexCount{};
        float _exposure{0.65f};
        float _lightIntensity{18.0f};
        float _threshold{2.0f};
        float _strength{1.0f};
        int _iterations{4};
        int _displayMode{};
        bool _enabled{true};
        bool _splitView{};
    };
} // namespace Eugenix::Vulkan::Tutorial
