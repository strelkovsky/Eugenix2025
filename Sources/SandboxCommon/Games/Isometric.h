#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <glm/gtc/noise.hpp>

namespace Eugenix::Sandbox::Games
{
    struct IsometricMap
    {
        enum class Terrain
        {
            Dirt,
            Snow
        };
        struct Tile
        {
            glm::vec2 position;
            Terrain terrain;
        };

        static constexpr int side = 6;
        static constexpr float panSpeed = 125.0f;
        std::array<Tile, side * side> tiles{};

        // Coordinates are relative to the first tile. The viewport selects the anchor.
        void Generate(float halfWidth, float halfHeight, uint32_t seed)
        {
            std::mt19937 rng(seed);
            const float layer = std::uniform_real_distribution<float>(1, 10)(rng);
            for (int row = 0; row < side; ++row)
            {
                for (int col = 0; col < side; ++col)
                {
                    const float noise = glm::simplex(glm::vec3(row * 0.2f, col * 0.2f, layer));
                    tiles[row * side + col] = {{(row + col) * halfWidth, (row - col) * halfHeight},
                                               noise <= -0.5f ? Terrain::Snow : Terrain::Dirt};
                }
            }
        }
    };
} // namespace Eugenix::Sandbox::Games
