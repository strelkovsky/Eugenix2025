#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevQuadTessellation51App final : public RasterLesson
    {
      public:
        OGLDevQuadTessellation51App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.tessellationShader = true;
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) float outerLeft{};
            alignas(16) float outerBottom{};
            alignas(16) float outerRight{};
            alignas(16) float outerTop{};
            alignas(16) float innerHorizontal{};
            alignas(16) float innerVertical{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int wireframePass{};
        };
        Pass<ProgramParams> _program{
            {"QuadTessellation.vert", "QuadTessellation.frag", "", "QuadTessellation"}};

      protected:
        Result<> prepareSample() override
        {

            int maxPatchVertices = 0;
            int maxLevel = 0;
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            maxPatchVertices = int(props.limits.maxTessellationPatchSize);
            maxLevel = int(props.limits.maxTessellationGenerationLevel);
            if (maxPatchVertices < 4 || maxLevel < 2)
            {
                return fail(ErrorKind::Unsupported, "Four-point tessellation patches are not supported");
            }
            _maxLevel = static_cast<float>(std::min(maxLevel, 32));

            _program.program.patchVertices = 4;
            const std::array<glm::vec3, 4> vertices = {
                {{-2.0f, -2.0f, 0.0f}, {2.0f, -2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {-2.0f, 2.0f, 0.0f}}};

            EX_ASSIGN(_vertexBuffer, storage(sizeof(vertices), vertices.data()));

            EX_TRY(_vertexArray.vertices(0, _vertexBuffer, sizeof(glm::vec3)));
            _vertexArray.attribute(0, 3, 0);
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            auto& program = _program;
            constexpr const char* patches[] = {"QuadTessellation", "QuadTessellationEven",
                                               "QuadTessellationOdd"};
            program.program.patch = patches[_spacing];
            use(program);
            program.params.viewProjection = viewProjection;
            program.params.outerLeft = _outer[0];
            program.params.outerBottom = _outer[1];
            program.params.outerRight = _outer[2];
            program.params.outerTop = _outer[3];
            program.params.innerHorizontal = _inner[0];
            program.params.innerVertical = _inner[1];
            select(_vertexArray);

            program.program.bias = true;

            program.params.wireframePass = 0;
            EX_TRY(vertices(4));
            program.program.bias = false;

            if (_wireframe)
            {

                program.program.wire = true;
                program.params.wireframePass = 1;
                EX_TRY(vertices(4));
                program.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 315.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 51: Quad Tessellation");

            const char* spacingModes[] = {"Equal spacing", "Fractional even", "Fractional odd"};
            ImGui::Combo("Spacing", &_spacing, spacingModes, IM_ARRAYSIZE(spacingModes));
            ImGui::SliderFloat("Outer left", &_outer[0], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer bottom", &_outer[1], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer right", &_outer[2], 0.0f, _maxLevel);
            ImGui::SliderFloat("Outer top", &_outer[3], 0.0f, _maxLevel);
            ImGui::SliderFloat("Inner horizontal", &_inner[0], 1.0f, _maxLevel);
            ImGui::SliderFloat("Inner vertical", &_inner[1], 1.0f, _maxLevel);
            ImGui::Checkbox("Show generated triangles", &_wireframe);
            ImGui::TextUnformatted("Outer level 0 discards the patch.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer* _vertexBuffer{};
        Mesh _vertexArray;

        std::array<float, 4> _outer{6.0f, 6.0f, 6.0f, 6.0f};
        std::array<float, 2> _inner{6.0f, 6.0f};
        float _maxLevel{32.0f};
        int _spacing{};
        bool _wireframe{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
