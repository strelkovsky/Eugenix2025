#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevHDR63App final : public RasterLesson
    {
      public:
        OGLDevHDR63App(const char* title, int frames) : RasterLesson(title, frames) {}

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
            {"HDRToneMapping_sceneProgram.vert", "HDRToneMapping_sceneProgram.frag"}};
        struct alignas(16) ToneProgramParams
        {
            alignas(16) int method{};
            alignas(16) float exposure{};
            alignas(16) int splitView{};
            alignas(16) int encodeSRGB{};
            alignas(16) float screenWidth{};
        };
        Pass<ToneProgramParams> _toneProgram{
            {"HDRToneMapping_toneProgram.vert", "HDRToneMapping_toneProgram.frag"}};
        struct alignas(16) TileProgramParams
        {
            int unused{};
        };
        Kernel<TileProgramParams> _tileProgram{"HDRToneMapping_tileProgram.comp"};
        struct alignas(16) AverageProgramParams
        {
            alignas(16) int tileCount{};
            alignas(16) int pixelCount{};
        };
        Kernel<AverageProgramParams> _averageProgram{"HDRToneMapping_averageProgram.comp"};
        Texture* _hdrColor{};
        Buffer* _tileSums{};
        Result<> resizeSample() override
        {
            EX_ASSIGN(_hdrColor, texture(extent));
            _hdrColor->nearest = true;
            _groupsX = (extent.width + 15) / 16;
            _groupsY = (extent.height + 15) / 16;
            EX_ASSIGN(_tileSums, targetBuffer(sizeof(float) * _groupsX * _groupsY));
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());

            const float initialAverage = 1.0f;

            EX_ASSIGN(_average, storage(sizeof(initialAverage), &initialAverage));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.015f, 0.020f, 0.035f, 1.0f);
            begin({_hdrColor}, depth);
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.lightIntensity = _lightIntensity;
            select(_meshArray);
            EX_TRY(drawScene());

            end();
            sample(_hdrColor);
            bindings.textures[0] = _hdrColor;
            bindings.vertices = _tileSums;
            bindings.instances = _average;

            EX_TRY(run(_tileProgram, _groupsX, _groupsY));

            _averageProgram.params.tileCount = static_cast<int>(_groupsX * _groupsY);
            _averageProgram.params.pixelCount = width() * height();
            EX_TRY(run(_averageProgram, 1, 1));

            encodedOutput = true;

            start(false);
            use(_toneProgram);

            _toneProgram.params.method = _method;
            _toneProgram.params.exposure = _exposure;
            _toneProgram.params.splitView = _splitView;
            _toneProgram.params.encodeSRGB = _encodeSRGB;
            _toneProgram.params.screenWidth = float(width());
            select(_screenArray);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 63: HDR and tone mapping");
            const char* methods[] = {"Clamp", "Reinhard", "Exposure", "Auto exposure"};
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Method", &_method, methods, IM_ARRAYSIZE(methods));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 4.0f, "%.2f");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 60.0f, "%.1f");
            ImGui::Checkbox("Split: clamp | selected", &_splitView);
            ImGui::Checkbox("Encode sRGB output", &_encodeSRGB);
            ImGui::TextUnformatted("Auto exposure uses GPU log-average luminance.");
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
            EX_TRY(drawObject({0.0f, -1.15f, 0.0f}, {5.0f, 0.15f, 5.0f}, {0.65f, 0.65f, 0.65f}, false));
            EX_TRY(drawObject({0.0f, 1.2f, -4.8f}, {5.0f, 2.2f, 0.15f}, {0.55f, 0.55f, 0.55f}, false));
            EX_TRY(drawObject({-4.8f, 1.2f, 0.0f}, {0.15f, 2.2f, 5.0f}, {0.55f, 0.55f, 0.55f}, false));
            EX_TRY(drawObject({-1.3f, -0.25f, -1.0f}, {0.7f, 0.75f, 0.7f}, {0.60f, 0.26f, 0.10f}, false));
            EX_TRY(drawObject({1.2f, -0.45f, 0.2f}, {0.55f, 0.55f, 0.55f}, {0.12f, 0.32f, 0.65f}, false));
            EX_TRY(drawObject({-2.2f, 1.5f, 1.4f}, {0.12f, 0.12f, 0.12f}, {1.0f, 0.35f, 0.18f}, true));
            EX_TRY(drawObject({2.2f, 1.7f, -1.5f}, {0.12f, 0.12f, 0.12f}, {0.18f, 0.40f, 1.0f}, true));
            EX_TRY(drawObject({0.0f, 3.2f, 0.0f}, {0.12f, 0.12f, 0.12f}, {1.0f, 0.90f, 0.68f}, true));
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
        Buffer* _average{};
        Mesh _meshArray;
        Mesh _screenArray;

        uint32_t _groupsX{};
        uint32_t _groupsY{};
        uint32_t _indexCount{};
        float _exposure{1.0f};
        float _lightIntensity{18.0f};
        int _method{1};
        bool _splitView{true};
        bool _encodeSRGB{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
