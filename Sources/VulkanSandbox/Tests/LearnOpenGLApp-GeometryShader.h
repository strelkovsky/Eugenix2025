#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnGeometryShaderData
    {
        struct PointVertex
        {
            glm::vec2 position;
            glm::vec3 color;
        };
        struct MeshVertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace LearnGeometryShaderData

    class LearnOpenGLGeometryShaderApp final : public RasterLesson
    {
      public:
        LearnOpenGLGeometryShaderApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.geometryShader = true;
        }

      private:
        struct alignas(16) HouseProgramParams
        {
            alignas(16) float houseSize{};
            alignas(16) float aspectCorrection{};
        };
        Pass<HouseProgramParams> _houseProgram{{"GeometryShader_houseProgram.vert",
                                                "GeometryShader_houseProgram.frag",
                                                "GeometryShader_houseProgram.geom"}};
        struct alignas(16) MeshProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float displacement{};
        };
        Pass<MeshProgramParams> _meshProgram{{"GeometryShader_meshProgram.vert",
                                              "GeometryShader_meshProgram.frag",
                                              "GeometryShader_meshProgram.geom"}};
        struct alignas(16) NormalProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float normalLength{};
        };
        Pass<NormalProgramParams> _normalProgram{{"GeometryShader_normalProgram.vert",
                                                  "GeometryShader_normalProgram.frag",
                                                  "GeometryShader_normalProgram.geom"}};

      protected:
        Result<> prepareSample() override
        {

            using namespace LearnGeometryShaderData;

            EX_TRY(createPoints());
            EX_TRY(createMesh());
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

            clearColor(0.04f, 0.055f, 0.085f, 1.0f);
            start();

            if (_mode == 0)
            {

                _houseProgram.program.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
                _houseProgram.program.useDepth = false;
                use(_houseProgram);
                _houseProgram.params.houseSize = _houseSize;
                _houseProgram.params.aspectCorrection = float(height()) / float(width());
                select(_pointsArray);
                EX_TRY(vertices(4));
                end();

                return {};
            }

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            auto model = glm::rotate(glm::mat4(1.0f), glm::radians(22.0f), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(-12.0f), glm::vec3(1, 0, 0));
            const float displacement =
                _mode == 1 ? _explosion * (_animate ? 0.5f + 0.5f * std::sin(_time) : 1.0f) : 0.0f;
            use(_meshProgram);
            _meshProgram.params.model = model;
            _meshProgram.params.viewProjection = viewProjection;
            _meshProgram.params.displacement = displacement;
            select(_meshArray);
            EX_TRY(vertices(_vertexCount));

            if (_mode == 2)
            {

                _normalProgram.program.compare = VK_COMPARE_OP_LESS_OR_EQUAL;
                use(_normalProgram);
                _normalProgram.params.model = model;
                _normalProgram.params.viewProjection = viewProjection;
                _normalProgram.params.normalLength = _normalLength;
                EX_TRY(vertices(_vertexCount));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Geometry Shader");
            const char* modes[] = {"Points to houses", "Exploding triangles", "Vertex normals"};
            ImGui::Combo("Exercise", &_mode, modes, IM_ARRAYSIZE(modes));
            if (_mode == 0)
            {
                ImGui::SliderFloat("House size", &_houseSize, 0.08f, 0.35f);
                ImGui::TextUnformatted("4 points -> 4 triangle strips, 5 vertices each.");
            }
            else if (_mode == 1)
            {
                ImGui::SliderFloat("Displacement", &_explosion, 0.0f, 2.0f);
                ImGui::Checkbox("Animate", &_animate);
                ImGui::TextUnformatted("Each triangle moves along its face normal.");
            }
            else
            {
                ImGui::SliderFloat("Normal length", &_normalLength, 0.1f, 1.5f);
                ImGui::TextUnformatted("Orange lines: normals at triangle vertices.");
                ImGui::TextUnformatted("Shared corners are repeated for each face.");
            }
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look (3D).");
            ImGui::End();
            return {};
        }

      private:
        Result<> createPoints()
        {

            using LearnGeometryShaderData::PointVertex;
            const std::array<PointVertex, 4> points = {{{{-0.5f, -0.5f}, {1.0f, 0.25f, 0.15f}},
                                                        {{0.5f, -0.5f}, {0.20f, 0.85f, 0.30f}},
                                                        {{0.5f, 0.5f}, {0.25f, 0.45f, 1.0f}},
                                                        {{-0.5f, 0.5f}, {0.95f, 0.65f, 0.15f}}}};

            EX_ASSIGN(_pointsBuffer, storage(sizeof(points), points.data()));

            EX_TRY(_pointsArray.vertices(0, _pointsBuffer, sizeof(PointVertex)));
            _pointsArray.attribute(0, 2, offsetof(PointVertex, position));
            _pointsArray.attribute(1, 3, offsetof(PointVertex, color));
            return {};
        }

        Result<> createMesh()
        {

            using LearnGeometryShaderData::MeshVertex;
            const std::array<glm::vec3, 6> positions = {{{0.0f, 1.5f, 0.0f},
                                                         {0.0f, -1.5f, 0.0f},
                                                         {1.2f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, 1.2f},
                                                         {-1.2f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, -1.2f}}};
            const std::array<std::array<int, 3>, 8> faces = {{{{0, 2, 3}},
                                                              {{0, 3, 4}},
                                                              {{0, 4, 5}},
                                                              {{0, 5, 2}},
                                                              {{1, 3, 2}},
                                                              {{1, 4, 3}},
                                                              {{1, 5, 4}},
                                                              {{1, 2, 5}}}};
            std::vector<MeshVertex> vertices;
            for (const auto& face : faces)
            {
                glm::vec3 a = positions[face[0]];
                glm::vec3 b = positions[face[1]];
                glm::vec3 c = positions[face[2]];
                glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
                if (glm::dot(normal, a + b + c) < 0.0f)
                {
                    std::swap(b, c);
                    normal = -normal;
                }
                vertices.push_back({a, normal});
                vertices.push_back({b, normal});
                vertices.push_back({c, normal});
            }
            _vertexCount = static_cast<uint32_t>(vertices.size());

            EX_ASSIGN(_meshBuffer, upload(vertices));

            EX_TRY(_meshArray.vertices(0, _meshBuffer, sizeof(MeshVertex)));
            _meshArray.attribute(0, 3, offsetof(MeshVertex, position));
            _meshArray.attribute(1, 3, offsetof(MeshVertex, normal));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 6.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer* _pointsBuffer{};
        Buffer* _meshBuffer{};
        Mesh _pointsArray;
        Mesh _meshArray;

        uint32_t _vertexCount{};
        float _houseSize{0.22f};
        float _explosion{1.0f};
        float _normalLength{0.6f};
        float _time{};
        int _mode{};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
