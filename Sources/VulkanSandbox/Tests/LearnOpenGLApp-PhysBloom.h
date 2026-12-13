#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLPhysBloomApp final : public RasterLesson
    {
      public:
        LearnOpenGLPhysBloomApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _blurProgram.program.blend = Blend::Add;
        }

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 albedo{};
            alignas(16) float lightIntensity{};
            alignas(16) int emissive{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"PhysBloom_sceneProgram.vert", "PhysBloom_sceneProgram.frag"}};
        struct alignas(16) ExtractProgramParams
        {
            int unused{};
        };
        Pass<ExtractProgramParams> _extractProgram{
            {"PhysBloom_extractProgram.vert", "PhysBloom_extractProgram.frag"}};
        struct alignas(16) BlurProgramParams
        {
            alignas(16) float filterRadius{};
        };
        Pass<BlurProgramParams> _blurProgram{{"PhysBloom_blurProgram.vert", "PhysBloom_blurProgram.frag"}};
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
            {"PhysBloom_compositeProgram.vert", "PhysBloom_compositeProgram.frag"}};
        Texture* _hdrColor{};
        std::array<Texture*, 5> _mipColor{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            auto size = extent;
            for (size_t i = 0; i < _mipColor.size(); ++i)
            {
                size.width = (size.width + 1) / 2;
                size.height = (size.height + 1) / 2;
                _mipWidths[i] = size.width;
                _mipHeights[i] = size.height;
                EX_ASSIGN(_mipColor[i], texture(size));
            }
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
            use(_extractProgram);

            Texture* source = _hdrColor;
            for (size_t i = 0; i < _mipColor.size(); ++i)
            {
                begin({_mipColor[i]});

                bindings.textures[0] = source;
                EX_TRY(vertices(3));
                end();
                sample(_mipColor[i]);
                source = _mipColor[i];
            }

            use(_blurProgram);

            _blurProgram.params.filterRadius = _filterRadius;
            for (int i = int(_mipColor.size()) - 2; i >= 0; --i)
            {
                begin({_mipColor[i]}, nullptr, true);

                bindings.textures[0] = _mipColor[i + 1];
                EX_TRY(vertices(3));
                end();
                sample(_mipColor[i]);
            }

            start(false);

            encodedOutput = true;

            bindings.textures[0] = _hdrColor;
            bindings.textures[1] = _mipColor[0];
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
            ImGui::Begin("LearnOpenGL: Physically Based Bloom");
            const char* modes[] = {"Composite", "HDR scene", "Bloom pyramid"};
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable bloom", &_enabled);
            ImGui::Checkbox("Split: no bloom | bloom", &_splitView);
            ImGui::SliderFloat("Bloom strength", &_strength, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Filter radius", &_filterRadius, 0.25f, 3.0f, "%.2f");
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

        std::array<int, 5> _mipWidths{};
        std::array<int, 5> _mipHeights{};
        uint32_t _indexCount{};
        float _exposure{0.65f};
        float _lightIntensity{18.0f};
        float _filterRadius{1.0f};
        float _strength{0.18f};
        int _displayMode{};
        bool _enabled{true};
        bool _splitView{};
    };
} // namespace Eugenix::Vulkan::Tutorial
