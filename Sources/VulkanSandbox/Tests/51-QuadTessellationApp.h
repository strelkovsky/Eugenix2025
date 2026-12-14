#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"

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
            program.program.patch = patches[_settings.spacing];
            use(program);
            program.params.viewProjection = viewProjection;
            program.params.outerLeft = _settings.outer[0];
            program.params.outerBottom = _settings.outer[1];
            program.params.outerRight = _settings.outer[2];
            program.params.outerTop = _settings.outer[3];
            program.params.innerHorizontal = _settings.inner[0];
            program.params.innerVertical = _settings.inner[1];
            select(_vertexArray);

            program.program.bias = true;

            program.params.wireframePass = 0;
            EX_TRY(vertices(4));
            program.program.bias = false;

            if (_settings.wireframe)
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
            Sandbox::UI::DrawQuadTessellation(_settings, _maxLevel);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0.0f, 0.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer* _vertexBuffer{};
        Mesh _vertexArray;

        Sandbox::UI::QuadTessellationSettings _settings;
        float _maxLevel{32.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial
