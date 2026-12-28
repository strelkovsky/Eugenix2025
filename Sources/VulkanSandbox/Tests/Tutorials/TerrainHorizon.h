#pragma once

#include "HeightField.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One annulus outside the nine streamed pages. Each side owns its
    // starting corner, so adjacent sides and successive rings share indices.
    struct TerrainHorizon
    {
        static constexpr uint32_t segments = 3 * HeightField::cells;
        static constexpr float inner = 3.f * HeightField::extent, outer = 40.f;

        static Geometry::MeshData topology()
        {
            Geometry::MeshData mesh;
            const auto ring = [&](float radius, uint32_t count)
            {
                const auto base = uint32_t(mesh.vertices.size());
                for (uint32_t side = 0; side < 4; ++side)
                    for (uint32_t i = 0; i < count; ++i)
                    {
                        const float x = float(i) * (2.f * radius / count) - radius;
                        const vec2 p = side == 0 ? vec2(x, -radius) : side == 1 ? vec2(radius, x) :
                                       side == 2 ? vec2(-x, radius) : vec2(-radius, -x);
                        mesh.vertices.push_back({{p.x, 0, p.y}, vec3(0, 1, 0), p / (2.f * HeightField::extent) + .5f, {}});
                    }
                return base;
            };
            const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c)
            {
                mesh.indices.insert(mesh.indices.end(), {a, b, c});
            };

            uint32_t count = segments;
            auto base = ring(inner, count);
            float step = 1.f / HeightField::scale;
            for (float radius = inner; radius < outer;)
            {
                const float target = radius < 8.f ? .25f : radius < 24.f ? .5f : 1.f;
                const uint32_t ratio = step < target && count % 4 == 0 ? 2 : 1;
                step *= ratio;
                radius += step;
                const uint32_t spans = count / ratio;
                const auto next = ring(radius, spans + 2);
                for (uint32_t side = 0; side < 4; ++side)
                {
                    const auto a = [&](uint32_t i) { return base + (side * count + i) % (4 * count); };
                    const auto b = [&](uint32_t i) { return next + (side * (spans + 2) + i) % (4 * (spans + 2)); };
                    triangle(a(0), b(1), b(0));
                    for (uint32_t i = 0; i < spans; ++i)
                    {
                        const auto j = i * ratio;
                        triangle(a(j), a(j + 1), b(i + 1));
                        triangle(a(j + 1), b(i + 2), b(i + 1));
                        if (ratio == 2)
                            triangle(a(j + 1), a(j + 2), b(i + 2));
                    }
                    triangle(a(count), b(spans + 2), b(spans + 1));
                }
                base = next;
                count = spans + 2;
            }
            return mesh;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
