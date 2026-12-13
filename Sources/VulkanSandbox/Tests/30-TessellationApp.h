#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace TessellationTutorial
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec2 uv;
        };
    } // namespace TessellationTutorial

    class OGLDevTessellationApp final : public RasterLesson
    {
      public:
        OGLDevTessellationApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.tessellationShader = true;
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float tessLevel{};
            alignas(16) int adaptive{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float displacement{};
            alignas(16) int wireframePass{};
        };
        Pass<ProgramParams> _program{{"Tessellation.vert", "Tessellation.frag", "", "Tessellation"}};

      protected:
        Result<> prepareSample() override
        {

            int patchVertices = 0, maxLevel = 0;
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            patchVertices = int(props.limits.maxTessellationPatchSize);
            maxLevel = int(props.limits.maxTessellationGenerationLevel);
            if (patchVertices < 3 || maxLevel < 1)
                return fail(ErrorKind::Unsupported,
                            "This device does not support three-point tessellation patches");
            _maxTessLevel = static_cast<float>(std::min(maxLevel, 32));
            _tessLevel = std::min(_tessLevel, _maxTessLevel);

            EX_TRY(createTerrain());

            clearColor(0.08f, 0.11f, 0.16f, 1.0f);
            return {};
        }

        void update(float deltaTime) override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
                    _wireframe = !_wireframe;
                if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd))
                    _displacement = std::min(3.f, _displacement + .1f);
                if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract))
                    _displacement = std::max(0.f, _displacement - .1f);
            }
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.tessLevel = _tessLevel;
            _program.params.adaptive = _adaptive ? 1 : 0;
            _program.params.displacement = _displacement;

            bindings.textures[0] = _heightMap;
            select(_vao);

            _program.program.bias = true;

            _program.params.wireframePass = 0;
            EX_TRY(indexed(6));
            _program.program.bias = false;
            if (_wireframe)
            {

                _program.program.wire = true;
                _program.params.wireframePass = 1;
                EX_TRY(indexed(6));
                _program.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(380, 185), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 30: Basic Tessellation");
            ImGui::SetNextItemWidth(200.0f);
            ImGui::SliderFloat("Tessellation level", &_tessLevel, 1.0f, _maxTessLevel, "%.0f");
            ImGui::SetNextItemWidth(200.0f);
            ImGui::SliderFloat("Displacement", &_displacement, 0.0f, 3.0f);
            ImGui::Checkbox("Adaptive to camera distance", &_adaptive);
            ImGui::Checkbox("Show generated triangles", &_wireframe);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::TextUnformatted("Z: toggle wireframe; +/-: displacement.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createTerrain()
        {

            using TessellationTutorial::Vertex;
            const std::vector<Vertex> vertices = {
                {{-4, 0, -4}, {0, 0}}, {{-4, 0, 4}, {0, 1}}, {{4, 0, 4}, {1, 1}}, {{4, 0, -4}, {1, 0}}};
            const std::vector<uint32_t> indices = {0, 1, 2, 0, 2, 3};
            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_indexBuffer, upload(indices));
            EX_TRY(_vao.vertices(0, _vertexBuffer, sizeof(Vertex)));
            _vao.indices = _indexBuffer;
            _vao.attribute(0, 3, offsetof(Vertex, position));
            _vao.attribute(1, 2, offsetof(Vertex, uv));

            constexpr int size = 128;
            std::vector<uint8_t> image(size * size);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const float u = float(x) / (size - 1), v = float(y) / (size - 1);
                    const auto hill = [](float x, float y, float cx, float cy, float scale)
                    {
                        const float dx = x - cx, dy = y - cy;
                        return std::exp(-(dx * dx + dy * dy) * scale);
                    };
                    const float h = std::clamp(0.65f * hill(u, v, 0.34f, 0.45f, 28.0f) +
                                                   0.45f * hill(u, v, 0.72f, 0.68f, 45.0f) +
                                                   0.16f * hill(u, v, 0.58f, 0.23f, 75.0f),
                                               0.0f, 1.0f);
                    image[y * size + x] = static_cast<uint8_t>(h * 255.0f);
                }

            EX_ASSIGN(_heightMap, pixels(size, size, VK_FORMAT_R8_UNORM, image.data(), image.size()));
            return {};
        }

        Camera _camera{glm::vec3(0, 4.5f, 8), glm::vec3(0, 1, 0), -90.0f, -28.0f, 4.0f, 0.12f};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _vao;
        Texture* _heightMap{};

        float _tessLevel{16.0f}, _maxTessLevel{32.0f}, _displacement{1.8f};
        bool _adaptive{true}, _wireframe{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
