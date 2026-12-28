#pragma once

#include "RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One immutable, scene-local surface shared by the ground mesh and scatter passes.
    struct HeightField
    {
        static constexpr uint32_t cells = 128;
        static constexpr float extent = 2.f;
        static constexpr float scale = cells / (2.f * extent);

        // Corner elevation, derivatives along X and Z, vegetation cover.
        std::vector<vec4> planes;

        vec4 sample(vec2 position) const
        {
            const auto p = clamp((position + extent) * scale, vec2(0), vec2(float(cells)));
            const auto x = std::min(uint32_t(p.x), cells - 1);
            const auto z = std::min(uint32_t(p.y), cells - 1);
            const vec2 f = p - vec2(x, z);
            const uint32_t upper = f.x + f.y > 1.f;
            const auto delta = (f - float(upper)) / scale;
            auto plane = planes[2 * (z * cells + x) + upper];
            plane.x = plane.x + delta.x * plane.y + delta.y * plane.z;
            return plane;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
