#pragma once
#include <utility>
#include "SandboxCommon/Simulation/Instancing.h"
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"

namespace Eugenix::Vulkan::Tutorial
{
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
            // Only the asteroid exercise has a 3D camera.
            if (_cameraRecorder.active())
                _settings.exercise = 1;
            if (_settings.exercise == 1)
            {
                moveCamera(_camera, deltaTime);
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
            if (_settings.exercise == 0)
            {
                _quadProgram.program.useDepth = false;
                use(_quadProgram);
                _quadProgram.params.useInstanceAttribute = _settings.useOffsets;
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
            _asteroidProgram.params.useInstancing = _settings.instanced;
            select(_rockArray);
            const auto start = std::chrono::steady_clock::now();
            if (_settings.instanced)
            {
                EX_TRY(indexed(_indexCount, static_cast<uint32_t>(_settings.count)));
                _drawCalls = 1;
            }
            else
            {
                for (int i = 0; i < _settings.count; ++i)
                {
                    _asteroidProgram.params.singleWorld = _matrices[i];
                    _asteroidProgram.params.singleIndex = i;
                    EX_TRY(indexed(_indexCount));
                }
                _drawCalls = static_cast<uint32_t>(_settings.count);
            }
            _submissionMs =
                std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawInstancing(_settings, maxInstances, _drawCalls, _submissionMs);
            return {};
        }

      private:
        Result<> createQuads()
        {

            using Sandbox::Simulation::Instancing::QuadVertex;
            const auto [vertices, offsets] = Sandbox::Simulation::Instancing::MakeQuads();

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

            using Sandbox::Simulation::Instancing::MeshVertex;
            auto [planetVertices, rockVertices, indices, matrices] =
                Sandbox::Simulation::Instancing::MakeAsteroidField();
            _matrices = std::move(matrices);
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_planetVertices, upload(planetVertices));

            EX_ASSIGN(_rockVertices, upload(rockVertices));

            EX_ASSIGN(_meshIndices, upload(indices));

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

        static constexpr int maxInstances = Sandbox::Simulation::Instancing::asteroidCount;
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
        Sandbox::UI::InstancingSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
