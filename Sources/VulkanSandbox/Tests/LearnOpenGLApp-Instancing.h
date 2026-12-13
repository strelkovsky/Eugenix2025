#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnInstancingData
    {
        struct QuadVertex
        {
            glm::vec2 position;
            glm::vec3 color;
        };
        struct MeshVertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace LearnInstancingData

    class LearnOpenGLInstancingApp final : public RasterLesson
    {
      public:
        LearnOpenGLInstancingApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            maxDraws = maxInstances + 8;
        }

      private:
        struct alignas(16) QuadProgramParams
        {
            alignas(16) int useInstanceAttribute{};
            alignas(16) float aspectCorrection{};
        };
        Pass<QuadProgramParams> _quadProgram{{"Instancing_quadProgram.vert", "Instancing_quadProgram.frag"}};
        struct alignas(16) AsteroidProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 singleWorld{};
            alignas(16) int useInstancing{};
            alignas(16) int singleIndex{};
            alignas(16) int planet{};
        };
        Pass<AsteroidProgramParams> _asteroidProgram{
            {"Instancing_asteroidProgram.vert", "Instancing_asteroidProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createQuads());
            EX_TRY(createAsteroidField());
            return {};
        }

        void update(float deltaTime) override
        {
            if (_exercise == 1)
            {
                _camera.keyControl(getKeys(), deltaTime);
                _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }

            clearColor(0.015f, 0.025f, 0.055f, 1.0f);
            start();
            if (_exercise == 0)
            {
                _quadProgram.program.useDepth = false;
                use(_quadProgram);
                _quadProgram.params.useInstanceAttribute = _useOffsets;
                _quadProgram.params.aspectCorrection = float(height()) / float(width());
                select(_quadArray);
                EX_TRY(vertices(6, 100));

                _drawCalls = 1;
                _submissionMs = 0.0f;
                end();
                return {};
            }

            const auto viewProjection =
                perspectiveNO(glm::radians(50.0f), float(width()) / float(height()), 0.1f, 150.0f) *
                _camera.CalculateViewMatrix();
            use(_asteroidProgram);
            _asteroidProgram.params.viewProjection = viewProjection;
            _asteroidProgram.params.useInstancing = false;
            _asteroidProgram.params.planet = true;
            _asteroidProgram.params.singleIndex = 0;
            _asteroidProgram.params.singleWorld = glm::scale(glm::mat4(1.0f), glm::vec3(3.0f));
            select(_planetArray);
            EX_TRY(indexed(_indexCount));

            _asteroidProgram.params.planet = false;
            _asteroidProgram.params.useInstancing = _instanced;
            select(_rockArray);
            const auto start = std::chrono::steady_clock::now();
            if (_instanced)
            {
                EX_TRY(indexed(_indexCount, static_cast<uint32_t>(_count)));
                _drawCalls = 1;
            }
            else
            {
                for (int i = 0; i < _count; ++i)
                {
                    _asteroidProgram.params.singleWorld = _matrices[i];
                    _asteroidProgram.params.singleIndex = i;
                    EX_TRY(indexed(_indexCount));
                }
                _drawCalls = static_cast<uint32_t>(_count);
            }
            _submissionMs =
                std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 240.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Instancing");
            const char* exercises[] = {"100 quads", "Asteroid field"};
            ImGui::Combo("Exercise", &_exercise, exercises, IM_ARRAYSIZE(exercises));
            if (_exercise == 0)
            {
                ImGui::Checkbox("Use instanced offset attribute", &_useOffsets);
                ImGui::TextUnformatted("Off: gl_InstanceID computes grid coordinates.");
                ImGui::TextUnformatted("On: offsets come from a buffer with divisor 1.");
                ImGui::TextUnformatted("100 quads, 1 draw call.");
            }
            else
            {
                ImGui::Checkbox("Use instanced draw", &_instanced);
                ImGui::SliderInt("Asteroids", &_count, 1, maxInstances);
                ImGui::Text("Asteroid draw calls: %u", _drawCalls);
                ImGui::Text("CPU submission: %.3f ms", _submissionMs);
                ImGui::TextWrapped("Timing excludes setup, GPU execution and the planet draw.");
                ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            }
            ImGui::End();
            return {};
        }

      private:
        Result<> createQuads()
        {

            using LearnInstancingData::QuadVertex;
            const std::array<QuadVertex, 6> vertices = {{{{-0.07f, 0.07f}, {1.0f, 0.20f, 0.20f}},
                                                         {{0.07f, -0.07f}, {0.20f, 1.0f, 0.20f}},
                                                         {{-0.07f, -0.07f}, {0.20f, 0.20f, 1.0f}},
                                                         {{-0.07f, 0.07f}, {1.0f, 0.20f, 0.20f}},
                                                         {{0.07f, 0.07f}, {0.20f, 1.0f, 1.0f}},
                                                         {{0.07f, -0.07f}, {0.20f, 1.0f, 0.20f}}}};
            std::array<glm::vec2, 100> offsets{};
            for (int i = 0; i < 100; ++i)
            {
                offsets[i] = glm::vec2(float(i % 10) - 4.5f, float(i / 10) - 4.5f) * 0.18f;
            }

            EX_ASSIGN(_quadVertices, storage(sizeof(vertices), vertices.data()));

            EX_ASSIGN(_quadOffsets, storage(sizeof(offsets), offsets.data()));

            EX_TRY(_quadArray.vertices(0, _quadVertices, sizeof(QuadVertex)));
            EX_TRY(_quadArray.vertices(1, _quadOffsets, sizeof(glm::vec2)));
            _quadArray.attribute(0, 2, offsetof(QuadVertex, position), 0);
            _quadArray.attribute(1, 3, offsetof(QuadVertex, color), 0);
            _quadArray.attribute(2, 2, 0, 1);
            _quadArray.layout.instanced[1] = true;
            return {};
        }

        Result<> createAsteroidField()
        {

            using LearnInstancingData::MeshVertex;
            constexpr int rings = 10;
            constexpr int segments = 16;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<MeshVertex> planetVertices;
            std::vector<MeshVertex> rockVertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                const float theta = pi * float(y) / float(rings);
                for (int x = 0; x <= segments; ++x)
                {
                    const float phi = 2.0f * pi * float(x) / float(segments);
                    const glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta),
                                      std::sin(theta) * std::sin(phi));
                    const float variation = 0.82f + 0.12f * std::sin(3.0f * phi) * std::sin(theta) +
                                            0.08f * std::cos(5.0f * theta);
                    planetVertices.push_back({n, n});
                    rockVertices.push_back({n * variation, n});
                }
            }
            for (int y = 0; y < rings; ++y)
            {
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * (segments + 1) + x);
                    const uint32_t b = a + segments + 1;
                    indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_planetVertices, upload(planetVertices));

            EX_ASSIGN(_rockVertices, upload(rockVertices));

            EX_ASSIGN(_meshIndices, upload(indices));

            std::mt19937 generator(2026);
            std::uniform_real_distribution<float> radialOffset(-2.2f, 2.2f);
            std::uniform_real_distribution<float> heightOffset(-0.9f, 0.9f);
            std::uniform_real_distribution<float> scaleDistribution(0.08f, 0.27f);
            std::uniform_real_distribution<float> angleDistribution(0.0f, 2.0f * pi);
            _matrices.reserve(maxInstances);
            for (int i = 0; i < maxInstances; ++i)
            {

                const float angle = angleDistribution(generator);
                const float radius = 10.0f + radialOffset(generator);
                const glm::vec3 position(std::sin(angle) * radius, heightOffset(generator),
                                         std::cos(angle) * radius);
                auto model = glm::translate(glm::mat4(1.0f), position);
                model = glm::rotate(model, angleDistribution(generator),
                                    glm::normalize(glm::vec3(0.4f, 0.6f, 0.8f)));
                model = glm::scale(model, glm::vec3(scaleDistribution(generator)));
                _matrices.push_back(model);
            }

            EX_ASSIGN(_instanceBuffer, upload(_matrices));

            EX_TRY(_planetArray.vertices(0, _planetVertices, sizeof(MeshVertex)));
            _planetArray.indices = _meshIndices;
            _planetArray.attribute(0, 3, offsetof(MeshVertex, position), 0);
            _planetArray.attribute(1, 3, offsetof(MeshVertex, normal), 0);

            EX_TRY(_rockArray.vertices(0, _rockVertices, sizeof(MeshVertex)));
            EX_TRY(_rockArray.vertices(1, _instanceBuffer, sizeof(glm::mat4)));
            _rockArray.indices = _meshIndices;
            _rockArray.attribute(0, 3, offsetof(MeshVertex, position), 0);
            _rockArray.attribute(1, 3, offsetof(MeshVertex, normal), 0);
            for (uint32_t column = 0; column < 4; ++column)
            {
                _rockArray.attribute(2 + column, 4, static_cast<uint32_t>(column * sizeof(glm::vec4)), 1);
            }
            _rockArray.layout.instanced[1] = true;
            EX_TRY(_planetArray.vertices(1, _instanceBuffer, sizeof(glm::mat4)));
            for (uint32_t column = 0; column < 4; column++)
                _planetArray.attribute(2 + column, 4, 16 * column, 1);
            _planetArray.layout.instanced[1] = true;
            return {};
        }

        static constexpr int maxInstances = 10000;
        Camera _camera{
            glm::vec3(0.0f, 15.0f, 28.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 8.0f, 0.12f};
        Buffer* _quadVertices{};
        Buffer* _quadOffsets{};
        Buffer* _planetVertices{};
        Buffer* _rockVertices{};
        Buffer* _meshIndices{};
        Buffer* _instanceBuffer{};
        Mesh _quadArray;
        Mesh _planetArray;
        Mesh _rockArray;

        std::vector<glm::mat4> _matrices;
        uint32_t _indexCount{};
        uint32_t _drawCalls{};
        float _submissionMs{};
        int _exercise{};
        int _count{2000};
        bool _useOffsets{true};
        bool _instanced{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
