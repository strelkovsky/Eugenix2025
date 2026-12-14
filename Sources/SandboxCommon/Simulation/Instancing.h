#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

namespace Eugenix::Sandbox::Simulation::Instancing
{
    constexpr int maxGridSide = 30;
    constexpr int asteroidCount = 10000;

    inline void UpdateGrid(std::vector<glm::mat4>& matrices, int side, float time)
    {
        constexpr float spacing = 1.25f;
        side = std::clamp(side, 0, maxGridSide);
        const int count = side * side;
        matrices.resize(count);
        for (int i = 0; i < count; ++i)
        {
            const int x = i % side, z = i / side;
            const float center = float(side - 1) * 0.5f;
            const float phase = time + float(i) * 0.16f;
            const glm::vec3 position{(float(x) - center) * spacing, 0.35f * std::sin(phase),
                                     (float(z) - center) * spacing};
            const auto translation = glm::translate(glm::mat4(1.0f), position);
            const auto rotation = glm::rotate(glm::mat4(1.0f), phase * 0.4f, glm::vec3(0, 1, 0));
            matrices[i] = glm::scale(translation * rotation, glm::vec3(0.38f));
        }
    }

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

    struct Quads
    {
        std::array<QuadVertex, 6> vertices;
        std::array<glm::vec2, 100> offsets;
    };

    inline Quads MakeQuads()
    {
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

        return {vertices, offsets};
    }

    struct AsteroidField
    {
        std::vector<MeshVertex> planet;
        std::vector<MeshVertex> rock;
        std::vector<uint32_t> indices;
        std::vector<glm::mat4> matrices;
    };

    inline AsteroidField MakeAsteroidField()
    {
        AsteroidField field;
        auto& [planetVertices, rockVertices, indices, matrices] = field;
        constexpr int rings = 10;
        constexpr int segments = 16;
        constexpr float pi = 3.14159265358979323846f;
        for (int y = 0; y <= rings; ++y)
        {
            const float theta = pi * float(y) / float(rings);
            for (int x = 0; x <= segments; ++x)
            {
                const float phi = 2.0f * pi * float(x) / float(segments);
                const glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta),
                                  std::sin(theta) * std::sin(phi));
                const float variation =
                    0.82f + 0.12f * std::sin(3.0f * phi) * std::sin(theta) + 0.08f * std::cos(5.0f * theta);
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
        std::mt19937 generator(2026);
        std::uniform_real_distribution<float> radialOffset(-2.2f, 2.2f);
        std::uniform_real_distribution<float> heightOffset(-0.9f, 0.9f);
        std::uniform_real_distribution<float> scaleDistribution(0.08f, 0.27f);
        std::uniform_real_distribution<float> angleDistribution(0.0f, 2.0f * pi);
        matrices.reserve(asteroidCount);
        for (int i = 0; i < asteroidCount; ++i)
        {

            const float angle = angleDistribution(generator);
            const float radius = 10.0f + radialOffset(generator);
            const glm::vec3 position(std::sin(angle) * radius, heightOffset(generator),
                                     std::cos(angle) * radius);
            auto model = glm::translate(glm::mat4(1.0f), position);
            model =
                glm::rotate(model, angleDistribution(generator), glm::normalize(glm::vec3(0.4f, 0.6f, 0.8f)));
            model = glm::scale(model, glm::vec3(scaleDistribution(generator)));
            matrices.push_back(model);
        }

        return field;
    }
} // namespace Eugenix::Sandbox::Simulation::Instancing
