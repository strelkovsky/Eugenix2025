#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"
#include "../../OpenGLSandbox/Render/Utils/TriangleAdjacency.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSilhouetteApp final : public RasterLesson
    {
      public:
        OGLDevSilhouetteApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.geometryShader = true;
            _config.vulkan.features.wideLines = true;
        }

      private:
        struct alignas(16) SurfaceProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 objectColor{};
            alignas(16) int unlit{};
        };
        Pass<SurfaceProgramParams> _surfaceProgram{
            {"Silhouette_surfaceProgram.vert", "Silhouette_surfaceProgram.frag"}};
        struct alignas(16) SilhouetteProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 lightPosition{};
        };
        Pass<SilhouetteProgramParams> _silhouetteProgram{{"Silhouette_silhouetteProgram.vert",
                                                          "Silhouette_silhouetteProgram.frag",
                                                          "Silhouette_silhouetteProgram.geom"}};

      protected:
        Result<> prepareSample() override
        {
            EX_TRY(createCube());

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            _lineWidth = std::clamp(3.f, props.limits.lineWidthRange[0], props.limits.lineWidthRange[1]);
            _silhouetteProgram.program.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
            _silhouetteProgram.program.lineWidth = _lineWidth;
            _silhouetteProgram.program.compare = VK_COMPARE_OP_LESS_OR_EQUAL;
            clearColor(0.055f, 0.07f, 0.10f, 1.0f);
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.rotateObject)
                _angle += deltaTime * 0.35f;
            if (_settings.animateLight)
            {
                _lightAngle += deltaTime * 0.7f;
                _settings.lightPosition = {3.0f * std::cos(_lightAngle), 2.5f, 3.0f * std::sin(_lightAngle)};
            }
        }

        Result<> drawSample() override
        {

            start();
            const glm::mat4 viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const glm::mat4 world = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));

            _surfaceProgram.program.bias = true;

            use(_surfaceProgram);
            _surfaceProgram.params.viewProjection = viewProjection;
            _surfaceProgram.params.world = world;
            _surfaceProgram.params.lightPosition = _settings.lightPosition;
            _surfaceProgram.params.objectColor = glm::vec3(0.38f, 0.58f, 0.78f);
            _surfaceProgram.params.unlit = 0;
            select(_surfaceVao);
            EX_TRY(indexed(_triangleIndexCount));
            _surfaceProgram.program.bias = false;

            if (_settings.showSilhouette)
            {

                use(_silhouetteProgram);
                _silhouetteProgram.params.viewProjection = viewProjection;
                _silhouetteProgram.params.world = world;
                _silhouetteProgram.params.lightPosition = _settings.lightPosition;
                select(_adjacencyVao);
                EX_TRY(indexed(_adjacencyIndexCount));
            }

            use(_surfaceProgram);
            _surfaceProgram.params.world =
                glm::scale(glm::translate(glm::mat4(1.0f), _settings.lightPosition), glm::vec3(0.10f));
            _surfaceProgram.params.objectColor = glm::vec3(1.0f, 0.83f, 0.3f);
            _surfaceProgram.params.unlit = 1;
            select(_surfaceVao);
            EX_TRY(indexed(_triangleIndexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                _settings.showSilhouette = !_settings.showSilhouette;
            if (ImGui::IsKeyPressed(ImGuiKey_P, false))
                _settings.animateLight = !_settings.animateLight;

            Sandbox::UI::DrawSilhouette(_settings);
            return {};
        }

      private:
        Result<> createCube()
        {

            using Vertex = Geometry::PositionNormalVertex;
            const auto box = Geometry::CreateBox(2, 2, 2);
            if (!box)
                return fail(ErrorKind::Initialization, box.error());

            const auto vertices = box->PositionNormals<Vertex>();
            const auto positions = box->Positions();
            const auto& triangles = box->indices;
            const auto adjacency = Render::Utils::BuildTriangleAdjacency(positions, triangles);
            _triangleIndexCount = static_cast<uint32_t>(triangles.size());
            _adjacencyIndexCount = static_cast<uint32_t>(adjacency.size());

            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_triangleBuffer, upload(triangles));
            EX_ASSIGN(_adjacencyBuffer, upload(adjacency));
            for (auto* vao : {&_surfaceVao, &_adjacencyVao})
            {
                EX_TRY((*vao).vertices(0, _vertexBuffer, sizeof(Vertex)));
                (*vao).attribute(0, 3, offsetof(Vertex, position));
                (*vao).attribute(1, 3, offsetof(Vertex, normal));
            }
            _surfaceVao.indices = _triangleBuffer;
            _adjacencyVao.indices = _adjacencyBuffer;
            return {};
        }

        Camera _camera{glm::vec3(0, 0, 6), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer *_vertexBuffer{}, *_triangleBuffer{}, *_adjacencyBuffer{};
        Mesh _surfaceVao, _adjacencyVao;

        uint32_t _triangleIndexCount{}, _adjacencyIndexCount{};
        Sandbox::UI::SilhouetteSettings _settings;
        float _angle{0.5f}, _lightAngle{}, _lineWidth{1.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial
