#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLAntiAliasingApp final : public RasterLesson
    {
      public:
        LearnOpenGLAntiAliasingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) int checker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"AntiAliasing_sceneProgram.vert", "AntiAliasing_sceneProgram.frag"}};
        struct alignas(16) ScreenProgramParams
        {
            alignas(16) int viewMode{};
            alignas(16) int hasMSAA{};
            alignas(16) float screenWidth{};
        };
        Pass<ScreenProgramParams> _screenProgram{
            {"AntiAliasing_screenProgram.vert", "AntiAliasing_screenProgram.frag"}};
        Result<> resizeSample() override
        {
            _targetWidth = std::max(1, width() >> _resolutionIndex);
            _targetHeight = std::max(1, height() >> _resolutionIndex);
            VkExtent2D size{uint32_t(_targetWidth), uint32_t(_targetHeight)};
            EX_ASSIGN(_single, texture(size, VK_FORMAT_R8G8B8A8_UNORM));
            _single->nearest = true;
            EX_ASSIGN(_singleZ, texture(size, depthFormat));
            _resolved = _single;
            if (!_supportedSamples.empty())
            {
                auto samples = VkSampleCountFlagBits(_supportedSamples[_sampleIndex]);
                EX_ASSIGN(_multi, texture(size, VK_FORMAT_R8G8B8A8_UNORM, 1, samples));
                EX_ASSIGN(_multiZ, texture(size, depthFormat, 1, samples));
                EX_ASSIGN(_resolved, texture(size, VK_FORMAT_R8G8B8A8_UNORM));
                _resolved->nearest = true;
            }
            return {};
        }

      protected:
        Result<> prepareSample() override
        {
            encodedOutput = true;

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            auto supported = props.limits.framebufferColorSampleCounts &
                             props.limits.framebufferDepthSampleCounts &
                             props.limits.framebufferStencilSampleCounts;
            for (int n : {2, 4, 8, 16, 32, 64})
                if (supported & n)
                    _supportedSamples.push_back(n);
            for (size_t i = 0; i < _supportedSamples.size(); ++i)
            {
                if (_supportedSamples[i] == 4)
                {
                    _sampleIndex = static_cast<int>(i);
                }
            }

            EX_TRY(createGeometry());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _angle += deltaTime * 0.4f;
            }
        }

        Result<> drawSample() override
        {
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(_targetWidth) / float(_targetHeight), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            select(_meshArray);

            clearColor(0.015f, 0.025f, 0.05f, 1.0f);
            begin({_single}, _singleZ);
            EX_TRY(drawScene());
            end();
            sample(_single);
            if (!_supportedSamples.empty())
            {
                begin({_multi}, _multiZ, false, _resolved);
                EX_TRY(drawScene());
                end();
                sample(_resolved);
            }
            begin({color});
            bindings.textures = {_single, _resolved};
            use(_screenProgram);
            _screenProgram.params.viewMode = _viewMode;
            _screenProgram.params.hasMSAA = !_supportedSamples.empty();
            _screenProgram.params.screenWidth = float(width());
            select(_screenArray);
            EX_TRY(vertices(3));
            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 280.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Anti Aliasing");
            const char* views[] = {"Split: 1x | MSAA", "No AA", "MSAA", "Difference x5"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            if (_supportedSamples.empty())
            {
                ImGui::TextUnformatted("No common multisample format; showing 1x only.");
            }
            else
            {
                const std::string current = std::to_string(_supportedSamples[_sampleIndex]) + "x";
                if (ImGui::BeginCombo("MSAA samples", current.c_str()))
                {
                    for (int i = 0; i < static_cast<int>(_supportedSamples.size()); ++i)
                    {
                        const std::string label = std::to_string(_supportedSamples[i]) + "x";
                        if (ImGui::Selectable(label.c_str(), i == _sampleIndex))
                        {
                            _sampleIndex = i;
                            targetsDirty = true;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            const char* scales[] = {"Full resolution", "Half resolution", "Quarter resolution"};
            if (ImGui::Combo("Scene resolution", &_resolutionIndex, scales, IM_ARRAYSIZE(scales)))
            {
                targetsDirty = true;
            }
            ImGui::Checkbox("Shader checker pattern", &_checker);
            ImGui::Checkbox("Animate rotation", &_animate);
            ImGui::Text("Scene target: %d x %d pixels", _targetWidth, _targetHeight);
            ImGui::TextUnformatted("Nearest scaling exposes individual scene pixels.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, const glm::vec3& tint,
                            float angle, bool checker)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::rotate(model, 0.22f, glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::scale(model, scale);
            _sceneProgram.params.model = model;
            _sceneProgram.params.tint = tint;
            _sceneProgram.params.checker = checker;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawScene()
        {
            clearColor(0.015f, 0.025f, 0.05f, 1.0f);

            EX_TRY(
                drawObject({0.0f, 0.0f, 0.0f}, {1.1f, 1.1f, 1.1f}, {0.95f, 0.70f, 0.20f}, _angle, _checker));
            EX_TRY(
                drawObject({-2.0f, 0.0f, -0.5f}, {0.08f, 2.0f, 0.10f}, {0.30f, 0.85f, 0.98f}, -0.5f, false));
            EX_TRY(drawObject({2.0f, 0.0f, -0.5f}, {0.08f, 2.0f, 0.10f}, {0.95f, 0.35f, 0.20f}, 0.4f, false));
            EX_TRY(drawObject({0.0f, -1.6f, -0.3f}, {2.4f, 0.05f, 0.10f}, {0.80f, 0.90f, 1.0f}, 0.3f, false));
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
            glm::vec3(3.0f, 2.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -113.0f, -14.0f, 3.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture *_single{}, *_multi{}, *_resolved{}, *_singleZ{}, *_multiZ{};
        std::vector<int> _supportedSamples;
        uint32_t _indexCount{};
        int _sampleIndex{};
        int _viewMode{};
        int _resolutionIndex{2};
        int _targetWidth{};
        int _targetHeight{};
        float _angle{0.4f};
        bool _checker{};
        bool _animate{};
    };
} // namespace Eugenix::Vulkan::Tutorial
