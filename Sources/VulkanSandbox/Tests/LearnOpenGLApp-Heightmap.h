#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnHeightmapData
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
        inline float sampleHeight(float x, float z)
        {
            return 2.4f * std::exp(-(x * x + z * z) / 80.0f) +
                   0.45f * std::sin(x * 0.55f) * std::cos(z * 0.45f) + 0.12f * std::sin(x * 1.7f + z * 1.2f);
        }
    } // namespace LearnHeightmapData

    class LearnOpenGLHeightmapApp final : public RasterLesson
    {
      public:
        LearnOpenGLHeightmapApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float heightScale{};
            alignas(16) int wireframePass{};
        };
        Pass<ProgramParams> _program{{"Heightmap.vert", "Heightmap.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createTerrain());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.035f, 0.055f, 0.08f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.heightScale = _heightScale;
            _program.params.wireframePass = false;
            select(_array);
            _program.program.bias = _wireframe;
            EX_TRY(indexed(_indexCount));
            if (_wireframe)
            {

                _program.program.bias = false;
                _program.program.wire = true;
                _program.params.wireframePass = true;
                EX_TRY(indexed(_indexCount));
                _program.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 160), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: CPU Heightmap");
            ImGui::SliderFloat("Height scale", &_heightScale, 0.0f, 3.0f);
            ImGui::Checkbox("Wireframe", &_wireframe);
            ImGui::Text("CPU grid: %d x %d; triangles: %u", gridSize, gridSize, _indexCount / 3);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createTerrain()
        {
            using LearnHeightmapData::Vertex;
            constexpr float extent = 15.0f;
            constexpr float step = 2.0f * extent / (gridSize - 1);
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int z = 0; z < gridSize; ++z)
            {
                for (int x = 0; x < gridSize; ++x)
                {
                    const float px = -extent + x * step;
                    const float pz = -extent + z * step;
                    const float dx = (LearnHeightmapData::sampleHeight(px + step, pz) -
                                      LearnHeightmapData::sampleHeight(px - step, pz)) /
                                     (2.0f * step);
                    const float dz = (LearnHeightmapData::sampleHeight(px, pz + step) -
                                      LearnHeightmapData::sampleHeight(px, pz - step)) /
                                     (2.0f * step);
                    vertices.push_back({{px, LearnHeightmapData::sampleHeight(px, pz), pz},
                                        glm::normalize(glm::vec3(-dx, 1.0f, -dz))});
                }
            }
            for (int z = 0; z < gridSize - 1; ++z)
            {
                for (int x = 0; x < gridSize - 1; ++x)
                {
                    const uint32_t a = uint32_t(z * gridSize + x);
                    const uint32_t b = a + gridSize;
                    indices.insert(indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }
            _indexCount = uint32_t(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(Vertex)));
            _array.indices = _indices;
            _array.attribute(0, 3, offsetof(Vertex, position));
            _array.attribute(1, 3, offsetof(Vertex, normal));
            return {};
        }

        static constexpr int gridSize = 97;
        Camera _camera{glm::vec3(0, 10, 24), glm::vec3(0, 1, 0), -90.0f, -22.0f, 8.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _array;

        uint32_t _indexCount{};
        float _heightScale{1.0f};
        bool _wireframe{};
    };
} // namespace Eugenix::Vulkan::Tutorial
