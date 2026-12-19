#pragma once

#include "Engine/Math/Cubemap.h"
#include <cstdint>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct LocalShadows
    {
        // Front door and both awnings in the exported scene. W is the influence radius.
        static constexpr uint32_t cafeCount = 6;
        static inline const std::array<glm::vec4, 12> lamps = {{
            {-2.95f, 4.1f, -3.58f, 4.f}, {-.85f, 4.1f, 1.25f, 4.f},
            {-1.76f, 4.5f, -7.58f, 4.f}, {-.01f, 4.5f, -11.65f, 4.f},
            {2.75f, 4.5f, 3.45f, 4.f}, {7.2f, 4.5f, 5.21f, 4.f},
            // Nearest Emissive_StreetLight fixtures. Place the source below the metal cap.
            {-3.34f, 6.55f, 7.44f, 11.f}, {-6.93f, 6.54f, -6.70f, 11.f},
            {-15.44f, 6.55f, 3.34f, 11.f}, {-2.81f, 6.55f, 16.06f, 11.f},
            {12.50f, 6.55f, 13.85f, 11.f}, {-21.44f, 5.95f, 1.94f, 11.f},
        }};
        static constexpr uint32_t tileSize = 256;
        static constexpr uint32_t columns = uint32_t(Math::Cubemap::Faces.size());
        static constexpr uint32_t rows = uint32_t(lamps.size());
        static constexpr uint32_t width = tileSize * columns;
        static constexpr uint32_t height(bool night)
        {
            return tileSize * (night ? rows : cafeCount);
        }
        static constexpr float nearPlane = .18f;
        // Render two guard texels beyond each cube edge for the PCF footprint.
        static constexpr float scale = 1.f - 4.f / tileSize;

        bool enabled = true, view{}, ready{};
        unsigned builds{};

        static Math::Cubemap::Matrices projections(glm::vec4 lamp)
        {
            auto faces = Math::Cubemap::ViewProjectionsNO(glm::vec3(lamp), nearPlane, lamp.w);
            glm::mat4 remap(1.f);
            remap[0][0] = remap[1][1] = scale;
            remap[2][2] = remap[3][2] = .5f;
            for (auto& face : faces)
                face = remap * face;
            return faces;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
