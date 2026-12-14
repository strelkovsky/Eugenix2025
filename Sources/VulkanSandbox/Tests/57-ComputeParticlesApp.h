#pragma once
#include "SandboxCommon/Simulation/Compute.h"
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Simulation.h"
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevComputeParticles57App final : public RasterLesson
    {
      public:
        OGLDevComputeParticles57App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.largePoints = true;
            _config.vulkan.demoteToHelper = true;
            _particleProgram.program.topology = _markerProgram.program.topology =
                VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
            _particleProgram.program.depthWrite = _markerProgram.program.depthWrite = false;
            _particleProgram.program.blend = _markerProgram.program.blend = Blend::AlphaAdd;
        }

      private:
        struct alignas(16) ParticleProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float pointSize{};
            alignas(16) glm::vec4 pointColor{};
        };
        Pass<ParticleProgramParams> _particleProgram{
            {"ComputeParticles_particleProgram.vert", "ComputeParticles_particleProgram.frag"}};
        struct alignas(16) MarkerProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 attractorA{};
            alignas(16) glm::vec3 attractorB{};
            alignas(16) float pointSize{};
            alignas(16) glm::vec4 pointColor{};
        };
        Pass<MarkerProgramParams> _markerProgram{
            {"ComputeParticles_markerProgram.vert", "ComputeParticles_markerProgram.frag"}};
        struct alignas(16) ComputeProgramParams
        {
            alignas(16) uint particleCount{};
            alignas(16) float deltaTime{};
            alignas(16) float strength{};
            alignas(16) float maxDistance{};
            alignas(16) glm::vec3 attractorA{};
            alignas(16) glm::vec3 attractorB{};
        };
        Kernel<ComputeProgramParams> _computeProgram{"ComputeParticles_computeProgram.comp"};

      protected:
        Result<> prepareSample() override
        {

            EX_ASSIGN(_positions, storage(maxParticles * sizeof(glm::vec4), nullptr));
            EX_ASSIGN(_velocities, storage(maxParticles * sizeof(glm::vec4), nullptr));

            EX_TRY(_particleArray.vertices(0, _positions, sizeof(glm::vec4)));
            _particleArray.attribute(0, 4, 0);

            EX_TRY(resetParticles());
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

            bindings.vertices = _positions;
            bindings.instances = _velocities;

            const int steps = _settings.paused ? 0 : _clock.Consume();
            for (int step = 0; step < steps; ++step)
            {
                _angle += 0.45f * fixedStep;
                const auto attractor = Sandbox::Simulation::Particles::Attractor(_angle);

                _computeProgram.params.particleCount = static_cast<uint32_t>(_settings.particleCount);
                _computeProgram.params.deltaTime = fixedStep;
                _computeProgram.params.strength = _settings.strength;
                _computeProgram.params.maxDistance = 25.0f;
                _computeProgram.params.attractorA = attractor;
                _computeProgram.params.attractorB = -attractor;
                const uint32_t groups =
                    (static_cast<uint32_t>(_settings.particleCount) + localSize - 1) / localSize;
                EX_TRY(run(_computeProgram, groups, 1));

            }

            clearColor(0.025f, 0.035f, 0.065f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const auto attractor = Sandbox::Simulation::Particles::Attractor(_angle);

            use(_particleProgram);
            _particleProgram.params.viewProjection = viewProjection;
            _particleProgram.params.pointSize = _settings.pointSize;
            _particleProgram.params.pointColor = glm::vec4(0.25f, 0.65f, 1.0f, 0.12f);
            select(_particleArray);
            EX_TRY(vertices(_settings.particleCount));

            use(_markerProgram);
            _markerProgram.params.viewProjection = viewProjection;
            _markerProgram.params.attractorA = attractor;
            _markerProgram.params.attractorB = -attractor;
            _markerProgram.params.pointSize = 15.0f;
            _markerProgram.params.pointColor = glm::vec4(1.0f, 0.30f, 0.10f, 1.0f);
            select(_markerArray);
            EX_TRY(vertices(2));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (Sandbox::UI::DrawComputeParticles(_settings, maxParticles))
            {
                EX_TRY(waitForFrames());
                EX_TRY(resetParticles());
            }
            return {};
        }

      private:
        Result<> resetParticles()
        {
            const auto [positions, velocities] = Sandbox::Simulation::Particles::MakeParticles();
            EX_TRY(_positions->write(positions.data(), positions.size() * sizeof(positions[0])));
            EX_TRY(_velocities->write(velocities.data(), velocities.size() * sizeof(velocities[0])));
            _clock.Reset();
            _angle = 0.0f;
            return {};
        }

        static constexpr int maxParticles = Sandbox::Simulation::Particles::maxParticles;
        static constexpr uint32_t localSize = 128;
        static constexpr float fixedStep = Sandbox::Simulation::Particles::fixedStep;

        Camera _camera{glm::vec3(0.0f, 0.0f, 25.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 5.0f, 0.12f};
        Buffer* _positions{};
        Buffer* _velocities{};
        Mesh _particleArray;
        Mesh _markerArray;

        Sandbox::UI::ComputeParticlesSettings _settings;
        float _angle{};
        Sandbox::Simulation::StepClock _clock{fixedStep, Sandbox::Simulation::Particles::maxSteps};
    };
} // namespace Eugenix::Vulkan::Tutorial
