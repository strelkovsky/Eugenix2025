#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One static map plus two cached crops with the same light-space Z range.
    struct CascadedShadows
    {
        static constexpr uint32_t size = 4096;
        static constexpr uint32_t tileSize = size / 2;
        static constexpr float width = 92.f;
        static constexpr std::array ends = {6.5f, 11.f};
        using Tiles = std::array<glm::vec4, ends.size()>;

        bool enabled = true, view{}, cache = true;
        Tiles cached{}, staticTiles{}; // Complete still atlas and static-only wind cache.
        std::array<unsigned, ends.size()> updates{}, staticUpdates{};

        void invalidate()
        {
            cached = {};
            staticTiles = {};
        }

        static Tiles fit(const glm::mat4& lightVP, glm::vec3 eye, glm::vec3 forward, float tanHalfFov, float aspect)
        {
            // Centre each bounding sphere on the far face of its split. It also
            // contains the camera and every point along the rays to those corners.
            const float slope = glm::max(1.f, tanHalfFov * std::sqrt(1.f + aspect * aspect));
            Tiles tiles{};
            for (size_t i = 0; i < tiles.size(); ++i)
            {
                const float end = ends[i];
                const glm::vec2 center(lightVP * glm::vec4(eye + forward * end, 1));
                // Quantise to whole blocks of 128 texels to keep the static scene
                // cached while moving. 15% padding covers snapping and PCSS taps.
                const float scale = (.5f * width) / std::ceil(end * slope / .85f);
                const float block = 2.f * 128.f / (tileSize * scale);
                tiles[i] = glm::vec4(glm::round(center / block) * block, scale, end);
            }
            return tiles;
        }

        static glm::mat4 projection(const glm::mat4& lightVP, glm::vec4 tile)
        {
            glm::mat4 crop(1.f);
            crop[0][0] = crop[1][1] = tile.z;
            crop[3][0] = -tile.x * tile.z;
            crop[3][1] = -tile.y * tile.z;
            return crop * lightVP;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
