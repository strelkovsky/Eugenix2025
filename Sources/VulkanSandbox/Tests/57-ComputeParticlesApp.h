#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Simulation.h"
#include <random>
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
            if (!_settings.paused)
            {
                _accumulator += std::clamp(deltaTime, 0.0f, fixedStep * maxSteps);
            }
        }

        Result<> drawSample() override
        {

            bindings.vertices = _positions;
            bindings.instances = _velocities;

            int steps = 0;
            while (!_settings.paused && _accumulator >= fixedStep && steps < maxSteps)
            {
                _angle += 0.45f * fixedStep;
                const auto attractor = attractorPosition();

                _computeProgram.params.particleCount = static_cast<uint32_t>(_settings.particleCount);
                _computeProgram.params.deltaTime = fixedStep;
                _computeProgram.params.strength = _settings.strength;
                _computeProgram.params.maxDistance = 25.0f;
                _computeProgram.params.attractorA = attractor;
                _computeProgram.params.attractorB = -attractor;
                const uint32_t groups =
                    (static_cast<uint32_t>(_settings.particleCount) + localSize - 1) / localSize;
                EX_TRY(run(_computeProgram, groups, 1));

                _accumulator -= fixedStep;
                ++steps;
            }

            clearColor(0.025f, 0.035f, 0.065f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const auto attractor = attractorPosition();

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
            if (Sandbox::UI::DrawComputeParticles(_settings, maxParticles, _accumulator))
            {
                EX_TRY(waitForFrames());
                EX_TRY(resetParticles());
            }
            return {};
        }

      private:
        glm::vec3 attractorPosition() const
        {
            return glm::vec3(4.0f * std::cos(_angle), 4.0f * std::sin(_angle), 0.0f);
        }

        Result<> resetParticles()
        {
            std::mt19937 random(57);
            std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);
            std::vector<glm::vec4> positions(maxParticles);
            std::vector<glm::vec4> velocities(maxParticles);
            for (int i = 0; i < maxParticles; ++i)
            {
                const glm::vec3 p(distribution(random), distribution(random), distribution(random));
                positions[i] = glm::vec4(p * 1.2f, 1.0f);
                velocities[i] = glm::vec4(-p.y * 1.4f, p.x * 1.4f, p.z * 0.2f, 0.0f);
            }

            EX_TRY(_positions->write(positions.data(), positions.size() * sizeof(positions[0])));
            EX_TRY(_velocities->write(velocities.data(), velocities.size() * sizeof(velocities[0])));
            _accumulator = 0.0f;
            _angle = 0.0f;
            return {};
        }

        static constexpr int maxParticles = 65536;
        static constexpr uint32_t localSize = 128;
        static constexpr float fixedStep = 1.0f / 120.0f;
        static constexpr int maxSteps = 8;

        Camera _camera{glm::vec3(0.0f, 0.0f, 25.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 5.0f, 0.12f};
        Buffer* _positions{};
        Buffer* _velocities{};
        Mesh _particleArray;
        Mesh _markerArray;

        Sandbox::UI::ComputeParticlesSettings _settings;
        float _angle{};
        float _accumulator{};
    };
} // namespace Eugenix::Vulkan::Tutorial
