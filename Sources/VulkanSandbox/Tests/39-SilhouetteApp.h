#pragma once
#include "Tutorials/RasterLesson.h"
#include "../../OpenGLSandbox/Render/Utils/TriangleAdjacency.h"
namespace Eugenix::Vulkan::Tutorial
{
    namespace SilhouetteTutorial
    {
        struct Vertex
        {
            glm::vec3 position, normal;
        };
    } // namespace SilhouetteTutorial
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

            using namespace SilhouetteTutorial;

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
            if (_rotateObject)
                _angle += deltaTime * 0.35f;
            if (_animateLight)
            {
                _lightAngle += deltaTime * 0.7f;
                _lightPosition = {3.0f * std::cos(_lightAngle), 2.5f, 3.0f * std::sin(_lightAngle)};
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
            _surfaceProgram.params.lightPosition = _lightPosition;
            _surfaceProgram.params.objectColor = glm::vec3(0.38f, 0.58f, 0.78f);
            _surfaceProgram.params.unlit = 0;
            select(_surfaceVao);
            EX_TRY(indexed(_triangleIndexCount));
            _surfaceProgram.program.bias = false;

            if (_showSilhouette)
            {

                use(_silhouetteProgram);
                _silhouetteProgram.params.viewProjection = viewProjection;
                _silhouetteProgram.params.world = world;
                _silhouetteProgram.params.lightPosition = _lightPosition;
                select(_adjacencyVao);
                EX_TRY(indexed(_adjacencyIndexCount));
            }

            use(_surfaceProgram);
            _surfaceProgram.params.world =
                glm::scale(glm::translate(glm::mat4(1.0f), _lightPosition), glm::vec3(0.10f));
            _surfaceProgram.params.objectColor = glm::vec3(1.0f, 0.83f, 0.3f);
            _surfaceProgram.params.unlit = 1;
            select(_surfaceVao);
            EX_TRY(indexed(_triangleIndexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(385.0f, 195.0f), ImGuiCond_Appearing);
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                _showSilhouette = !_showSilhouette;
            if (ImGui::IsKeyPressed(ImGuiKey_P, false))
                _animateLight = !_animateLight;
            ImGui::Begin("OGLDev 39: Silhouette Detection");
            ImGui::TextWrapped("Red edges separate faces oriented toward and away from the point light.");
            ImGui::Checkbox("Show silhouette", &_showSilhouette);
            ImGui::Checkbox("Animate light", &_animateLight);
            if (ImGui::SliderFloat3("Light position", &_lightPosition.x, -5.0f, 5.0f))
                _animateLight = false;
            ImGui::Checkbox("Rotate object", &_rotateObject);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::TextUnformatted("Tab: toggle silhouette. P: pause light.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createCube()
        {

            using SilhouetteTutorial::Vertex;
            const std::array<glm::vec3, 6> normals = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> tangents = {
                {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}}};
            std::vector<Vertex> vertices;
            std::vector<glm::vec3> positions;
            std::vector<uint32_t> triangles;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (const auto& p : corners)
                {
                    vertices.push_back({p, n});
                    positions.push_back(p);
                }
                triangles.insert(triangles.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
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
        glm::vec3 _lightPosition{3.0f, 2.5f, 0.0f};
        float _angle{0.5f}, _lightAngle{}, _lineWidth{1.0f};
        bool _animateLight{true}, _rotateObject{true}, _showSilhouette{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
