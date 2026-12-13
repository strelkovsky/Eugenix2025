#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevProjectedTexture67App final : public RasterLesson
    {
      public:
        OGLDevProjectedTexture67App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) DepthProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 lightViewProjection{};
        };
        Pass<DepthProgramParams> _depthProgram{
            {"ProjectedTexture_depthProgram.vert", "ProjectedTexture_depthProgram.frag"}};
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 projectorViewProjection{};
            alignas(16) glm::vec3 projectorPosition{};
            alignas(16) glm::vec3 tint{};
            alignas(16) float intensity{};
            alignas(16) float depthBias{};
            alignas(16) int projectionEnabled{};
            alignas(16) int useOcclusion{};
            alignas(16) int displayMode{};
            alignas(16) int splitView{};
            alignas(16) float screenWidth{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"ProjectedTexture_sceneProgram.vert", "ProjectedTexture_sceneProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createPattern());
            EX_ASSIGN(_depthMap, texture({shadowSize, shadowSize}, VK_FORMAT_D32_SFLOAT, 1));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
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

            const glm::vec3 projectorPosition(_projectorPosition.x +
                                                  (_animate ? std::sin(_time * 0.5f) * 1.5f : 0.0f),
                                              _projectorPosition.y, _projectorPosition.z);
            const auto projectorViewProjection =
                perspectiveNO(glm::radians(_fov), 1.0f, 0.2f, 25.0f) *
                glm::lookAt(projectorPosition, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({}, _depthMap);

            use(_depthProgram);
            _depthProgram.params.lightViewProjection = projectorViewProjection;
            select(_meshArray);
            EX_TRY(drawScene(_depthProgram));
            end();
            sample(_depthMap);

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            bindings.compareMask = 2;
            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            _sceneProgram.params.projectorViewProjection = projectorViewProjection;
            _sceneProgram.params.projectorPosition = projectorPosition;

            _sceneProgram.params.intensity = _intensity;
            _sceneProgram.params.depthBias = _bias;
            _sceneProgram.params.projectionEnabled = _enabled;
            _sceneProgram.params.useOcclusion = _occlusion;
            _sceneProgram.params.displayMode = _displayMode;
            _sceneProgram.params.splitView = _splitView;
            _sceneProgram.params.screenWidth = float(width());
            bindings.textures[0] = _pattern;
            bindings.textures[1] = _depthMap;
            select(_meshArray);
            EX_TRY(drawScene(_sceneProgram));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 330.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 67: Projected textures");
            const char* modes[] = {"Projection", "Projected UV", "Projector frustum", "Depth visibility"};
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable projector", &_enabled);
            ImGui::Checkbox("Depth occlusion", &_occlusion);
            ImGui::Checkbox("Split: no projection | projection", &_splitView);
            ImGui::Checkbox("Animate projector", &_animate);
            ImGui::SliderFloat("Projector X", &_projectorPosition.x, -5.0f, 5.0f);
            ImGui::SliderFloat("Projector height", &_projectorPosition.y, 1.0f, 8.0f);
            ImGui::SliderFloat("Projector distance", &_projectorPosition.z, 1.0f, 9.0f);
            ImGui::SliderFloat("Field of view", &_fov, 20.0f, 90.0f, "%.0f deg");
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 3.0f);
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.01f, "%.4f");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createPattern()
        {
            constexpr int size = 512;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<uint8_t> image(size * size * 4);
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) / size;
                    const float v = (float(y) + 0.5f) / size;
                    const float dx = u - 0.5f;
                    const float dy = v - 0.5f;
                    const float radius = std::sqrt(dx * dx + dy * dy);
                    const bool grid = (x % 64 < 3) || (y % 64 < 3);
                    const bool ring = std::abs(radius - 0.32f) < 0.012f || std::abs(radius - 0.17f) < 0.009f;
                    const bool cross = (std::abs(dx) < 0.01f || std::abs(dy) < 0.01f) && radius < 0.39f;
                    const float fade =
                        std::clamp((0.49f - std::max(std::abs(dx), std::abs(dy))) * 25.0f, 0.0f, 1.0f);
                    const float wave = 0.5f + 0.5f * std::cos(2.0f * pi * (u + v));
                    glm::vec3 rgb = glm::vec3(0.20f + 0.55f * u, 0.22f + 0.48f * v, 0.20f + 0.50f * wave);
                    if (grid || ring || cross)
                    {
                        rgb = glm::vec3(1.0f, 0.95f, 0.72f);
                    }
                    rgb *= fade;
                    auto* pixel = image.data() + (y * size + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(rgb.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(rgb.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(rgb.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }

            EX_ASSIGN(_pattern,
                      pixels(size, size, VK_FORMAT_R8G8B8A8_SRGB, image.data(), image.size(), true));
            return {};
        }

        Result<> drawObject(auto& program, const glm::vec3& position, const glm::vec3& scale,
                            const glm::vec3& tint)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            program.params.model = model;
            if constexpr (requires { program.params.tint; })
                program.params.tint = tint;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawScene(auto& program)
        {
            EX_TRY(drawObject(program, {0.0f, -1.15f, 0.0f}, {5.0f, 0.15f, 5.0f}, {0.70f, 0.70f, 0.70f}));
            EX_TRY(drawObject(program, {0.0f, 1.4f, -4.1f}, {5.0f, 2.6f, 0.15f}, {0.78f, 0.78f, 0.78f}));
            EX_TRY(drawObject(program, {-0.8f, -0.15f, -1.25f}, {0.8f, 0.85f, 0.65f}, {0.82f, 0.68f, 0.55f}));
            EX_TRY(drawObject(program, {1.4f, -0.45f, -2.35f}, {0.55f, 0.55f, 0.55f}, {0.50f, 0.72f, 0.85f}));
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

        static constexpr int shadowSize = 1024;
        Camera _camera{
            glm::vec3(6.0f, 4.5f, 10.0f), glm::vec3(0.0f, 1.0f, 0.0f), -120.0f, -19.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;

        Texture* _pattern{};
        Texture* _depthMap{};
        glm::vec3 _projectorPosition{2.5f, 4.0f, 5.0f};
        uint32_t _indexCount{};
        float _fov{48.0f};
        float _intensity{1.5f};
        float _bias{0.0015f};
        float _time{};
        int _displayMode{};
        bool _enabled{true};
        bool _occlusion{true};
        bool _splitView{};
        bool _animate{};
    };
} // namespace Eugenix::Vulkan::Tutorial
