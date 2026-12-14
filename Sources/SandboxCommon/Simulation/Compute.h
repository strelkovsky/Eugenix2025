#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>
#include <glm/glm.hpp>

namespace Eugenix::Sandbox::Simulation
{
    class StepClock
    {
      public:
        StepClock(float step, int limit) : _step(step), _limit(limit) {}

        void Accumulate(float dt, bool paused)
        {
            if (paused)
            {
                Reset();
                return;
            }
            _accumulator += std::clamp(dt, 0.0f, _step * _limit);
        }

        int Consume()
        {
            int steps = 0;
            while (_accumulator >= _step && steps < _limit)
            {
                _accumulator -= _step;
                ++steps;
            }
            return steps;
        }

        void Reset()
        {
            _accumulator = 0.0f;
        }

      private:
        float _step;
        int _limit;
        float _accumulator{};
    };

    struct InitialState
    {
        std::vector<glm::vec4> positions;
        std::vector<glm::vec4> velocities;
    };

    namespace Particles
    {
        constexpr int maxParticles = 65536;
        constexpr float fixedStep = 1.0f / 120.0f;
        constexpr int maxSteps = 8;

        inline glm::vec3 Attractor(float angle)
        {
            return {4.0f * std::cos(angle), 4.0f * std::sin(angle), 0.0f};
        }

        inline InitialState MakeParticles()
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

            return {std::move(positions), std::move(velocities)};
        }
    } // namespace Particles

    namespace Cloth
    {
        constexpr int gridSize = 32;
        constexpr float clothSize = 4.5f;
        constexpr float spacing = clothSize / (gridSize - 1);
        constexpr float fixedStep = 1.0f / 1200.0f;
        constexpr int maxSteps = 40;

        inline std::vector<uint32_t> MakeIndices()
        {
            std::vector<uint32_t> indices;
            indices.reserve((gridSize - 1) * (gridSize - 1) * 6);
            for (int y = 0; y < gridSize - 1; ++y)
            {
                for (int x = 0; x < gridSize - 1; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * gridSize + x);
                    const uint32_t b = a + gridSize;
                    indices.insert(indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }

            return indices;
        }

        inline InitialState MakeCloth()
        {
            std::vector<glm::vec4> positions(gridSize * gridSize);
            std::vector<glm::vec4> velocities(gridSize * gridSize, glm::vec4(0.0f));
            for (int y = 0; y < gridSize; ++y)
            {
                for (int x = 0; x < gridSize; ++x)
                {
                    const float u = float(x) / (gridSize - 1);
                    const float v = float(y) / (gridSize - 1);
                    const float z = 0.2f * std::sin(u * 3.14159265f) * std::sin(v * 3.14159265f);
                    positions[y * gridSize + x] =
                        glm::vec4((u - 0.5f) * clothSize, 2.2f - v * clothSize, z, 1.0f);
                }
            }

            return {std::move(positions), std::move(velocities)};
        }
    } // namespace Cloth
} // namespace Eugenix::Sandbox::Simulation
