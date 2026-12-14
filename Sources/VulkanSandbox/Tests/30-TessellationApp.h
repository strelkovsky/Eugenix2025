#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"
#include "SandboxCommon/Imaging/Patterns.h"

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
            _settings.tessLevel = std::min(_settings.tessLevel, _maxTessLevel);

            EX_TRY(createTerrain());

            clearColor(0.08f, 0.11f, 0.16f, 1.0f);
            return {};
        }

        void update(float deltaTime) override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
                    _settings.wireframe = !_settings.wireframe;
                if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd))
                    _settings.displacement = std::min(3.f, _settings.displacement + .1f);
                if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract))
                    _settings.displacement = std::max(0.f, _settings.displacement - .1f);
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
            _program.params.tessLevel = _settings.tessLevel;
            _program.params.adaptive = _settings.adaptive ? 1 : 0;
            _program.params.displacement = _settings.displacement;

            bindings.textures[0] = _heightMap;
            select(_vao);

            _program.program.bias = true;

            _program.params.wireframePass = 0;
            EX_TRY(indexed(6));
            _program.program.bias = false;
            if (_settings.wireframe)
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
            Sandbox::UI::DrawTessellation(_settings, _maxTessLevel);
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

            EX_ASSIGN(_heightMap, pixels(Sandbox::Patterns::TerrainHeight(), VK_FORMAT_R8_UNORM));
            return {};
        }

        Camera _camera{glm::vec3(0, 4.5f, 8), glm::vec3(0, 1, 0), -90.0f, -28.0f, 4.0f, 0.12f};
        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _vao;
        Texture* _heightMap{};

        Sandbox::UI::TessellationSettings _settings;
        float _maxTessLevel{32.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial
