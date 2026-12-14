#pragma once
#include "SandboxCommon/Simulation/Compute.h"
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Simulation.h"
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevComputeCloth61App final : public RasterLesson
    {
      public:
        OGLDevComputeCloth61App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) RenderProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int gridSize{};
            alignas(16) int wireframePass{};
        };
        Pass<RenderProgramParams> _renderProgram{
            {"ComputeCloth_renderProgram.vert", "ComputeCloth_renderProgram.frag"}};
        struct alignas(16) SimulationProgramParams
        {
            alignas(16) int gridSize{};
            alignas(16) float restLength{};
            alignas(16) float deltaTime{};
            alignas(16) float stiffness{};
            alignas(16) float damping{};
            alignas(16) float wind{};
        };
        Kernel<SimulationProgramParams> _simulationProgram{"ComputeCloth_simulationProgram.comp"};
        struct alignas(16) NormalProgramParams
        {
            alignas(16) int gridSize{};
        };
        Kernel<NormalProgramParams> _normalProgram{"ComputeCloth_normalProgram.comp"};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createBuffers());
            EX_TRY(resetCloth());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            _clock.Accumulate(deltaTime, _settings.paused);
        }

        Result<> drawSample() override
        {

            const int steps = _settings.paused ? 0 : _clock.Consume();
            for (int step = 0; step < steps; ++step)
            {
                const int next = 1 - _current;
                bindings.vertices = _positions[_current];
                bindings.instances = _positions[next];
                bindings.extra = _velocities[_current];
                bindings.auxiliary = _velocities[next];

                _simulationProgram.params.gridSize = gridSize;
                _simulationProgram.params.restLength = spacing;
                _simulationProgram.params.deltaTime = fixedStep;
                _simulationProgram.params.stiffness = _settings.stiffness;
                _simulationProgram.params.damping = _settings.damping;
                _simulationProgram.params.wind = _settings.wind * (0.65f + 0.35f * std::sin(_time));
                EX_TRY(run(_simulationProgram, groups, groups));

                _current = next;
                _time += fixedStep;
            }

            bindings.vertices = _positions[_current];
            bindings.instances = _normals;

            _normalProgram.params.gridSize = gridSize;
            EX_TRY(run(_normalProgram, groups, groups));

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_renderProgram);
            _renderProgram.params.viewProjection = viewProjection;
            _renderProgram.params.gridSize = gridSize;
            EX_TRY(_vertexArray.vertices(0, _positions[_current], sizeof(glm::vec4)));
            select(_vertexArray);

            _renderProgram.program.bias = true;

            _renderProgram.params.wireframePass = 0;
            EX_TRY(indexed(_indexCount));
            _renderProgram.program.bias = false;
            if (_settings.wireframe)
            {

                _renderProgram.program.wire = true;
                _renderProgram.params.wireframePass = 1;
                EX_TRY(indexed(_indexCount));
                _renderProgram.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (Sandbox::UI::DrawComputeCloth(_settings))
            {
                EX_TRY(waitForFrames());
                EX_TRY(resetCloth());
            }
            return {};
        }

      private:
        Result<> createBuffers()
        {

            constexpr size_t bytes = gridSize * gridSize * sizeof(glm::vec4);
            for (auto& buffer : _positions)
            {

                EX_ASSIGN(buffer, storage(bytes, nullptr));
            }
            for (auto& buffer : _velocities)
            {

                EX_ASSIGN(buffer, storage(bytes, nullptr));
            }

            EX_ASSIGN(_normals, storage(bytes, nullptr));

            const auto indices = Sandbox::Simulation::Cloth::MakeIndices();
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_vertexArray.vertices(0, _positions[0], sizeof(glm::vec4)));
            EX_TRY(_vertexArray.vertices(1, _normals, sizeof(glm::vec4)));
            _vertexArray.indices = _indices;
            _vertexArray.attribute(0, 4, 0, 0);
            _vertexArray.attribute(1, 4, 0, 1);
            return {};
        }

        Result<> resetCloth()
        {
            const auto [positions, velocities] = Sandbox::Simulation::Cloth::MakeCloth();
            for (auto& buffer : _positions)
            {
                EX_TRY(buffer->write(positions.data(), positions.size() * sizeof(positions[0])));
            }
            for (auto& buffer : _velocities)
            {
                EX_TRY(buffer->write(velocities.data(), velocities.size() * sizeof(velocities[0])));
            }
            _current = 0;
            _time = 0.0f;
            _clock.Reset();
            return {};
        }

        static constexpr int gridSize = Sandbox::Simulation::Cloth::gridSize;
        static constexpr int groups = (gridSize + 7) / 8;
        static constexpr float spacing = Sandbox::Simulation::Cloth::spacing;
        static constexpr float fixedStep = Sandbox::Simulation::Cloth::fixedStep;

        Camera _camera{glm::vec3(0.0f, -0.5f, 12.5f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 4.0f, 0.12f};
        std::array<Buffer*, 2> _positions;
        std::array<Buffer*, 2> _velocities;
        Buffer* _normals{};
        Buffer* _indices{};
        Mesh _vertexArray;

        uint32_t _indexCount{};
        int _current{};
        float _time{};
        Sandbox::Simulation::StepClock _clock{fixedStep, Sandbox::Simulation::Cloth::maxSteps};
        Sandbox::UI::ComputeClothSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
