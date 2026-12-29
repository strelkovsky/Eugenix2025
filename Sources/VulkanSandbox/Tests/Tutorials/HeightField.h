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

        struct Shading
        {
            // Order matches the terrain material modes in BistroGltfTerrain.glsl.
            static constexpr std::array names{"baked", "planar", "triplanar", "weights"};
            int mode = 2;
            float frequency = 1.8f, sharpness = 4.f, strength = 1.f;

            float detailStrength = .85f, detailFrequency = 7.f, detailDistance = 2.8f;

            float distanceFog{};
            vec4 climate{0.f, .5f, 1.f, 0.f}; // Seed, moisture, region size, mode (off, shaded, map).
            vec4 water{-.08f, 0.f, 1.f, 0.f}; // Level, shore height (zero disables), waves, reserved.
            bool planarWater = true;
            bool gpuWater = true;
            bool adaptiveWater = true;
            bool staggerWater = true;
            enum WaterResolution { WaterAdaptive, WaterHalf, WaterQuarter };
            int waterResolution = WaterAdaptive;
            int reflectionInterval = 2;
            int reflectionReprojection = 1;
            float reflectionPixels = 2.f;
            vec2 waterLight{1.f, 1.f}; // Caustic gain and underwater density.
            enum UnderwaterView { UnderwaterOff, UnderwaterScene, UnderwaterTIR };
            int underwaterView = UnderwaterScene;
            float underwaterIOR = 1.333f;
            float waterShafts = 1.f;
            float waterlineRadius = .045f;
            float particleDensity = .55f;
            float particleSpeed = 1.f;
            vec2 waterOptics{1.f, 1.f}; // Reflection and refraction weights.
            vec4 details() const { return {detailStrength, detailFrequency, detailDistance, distanceFog}; }
            vec4 parameters() const { return {float(mode), frequency, sharpness, strength}; }
            bool operator==(const Shading&) const = default;
        };

        static constexpr uint32_t chunkSide = 16;
        static constexpr uint32_t across = cells / chunkSide;
        static constexpr uint32_t chunkCount = across * across;
        static constexpr uint32_t finePlanes = cells * cells * 2;
        static_assert(cells % chunkSide == 0 && chunkSide % 4 == 0);

        struct Level
        {
            std::vector<uint32_t> indices;
            float error{};
        };
        using Chunk = std::array<Level, 2>;

        // Each coarse quad is a centre fan. Only the outer sides of the chunk
        // split into unit segments, so all three levels have identical boundary edges.
        Level simplify(const Geometry::MeshData& mesh, uint32_t originX, uint32_t originZ, uint32_t step)
        {
            Level level;
            const auto index = [](uint32_t x, uint32_t z) { return z * (chunkSide + 1) + x; };
            const uint32_t first = step == 2 ? finePlanes : 2 * finePlanes;
            for (uint32_t z = 0; z < chunkSide; z += step)
                for (uint32_t x = 0; x < chunkSide; x += step)
                {
                    const auto cell = ((originZ + z) / step) * (cells / step) + (originX + x) / step;
                    const auto center = index(x + step / 2, z + step / 2);
                    const auto p = mesh.vertices[center].position;
                    for (uint32_t side = 0; side < 4; ++side)
                    {
                        const bool vertical = side < 2;
                        const auto fixed = (vertical ? x : z) + (side % 2) * step;
                        const auto stride = fixed == 0 || fixed == chunkSide ? 1u : step;
                        const auto vertex = [&](uint32_t k)
                        {
                            return vertical ? index(fixed, z + k) : index(x + k, fixed);
                        };
                        for (uint32_t k = 0; k < step; k += stride)
                        {
                            auto a = vertex(k), b = vertex(k + stride);
                            if (side == 1 || side == 2)
                                std::swap(a, b);
                            level.indices.insert(level.indices.end(), {center, a, b});
                            const auto q = mesh.vertices[a].position, r = mesh.vertices[b].position;
                            const auto n = cross(q - p, r - p);
                            const vec4 plane(p.y, -n.x / n.y, -n.z / n.y, 0.f);
                            // Direct lookup from the grass shader, including unsplit sides.
                            const auto slot = first + (4 * cell + side) * step + k;
                            std::fill_n(planes.begin() + slot, stride, plane);

                            // A piecewise linear difference peaks at a vertex of the overlay:
                            // fine vertices or crossings with X, Z and X+Z grid lines.
                            const auto measure = [&](vec2 d)
                            {
                                const float y = p.y + (plane.y * d.x + plane.z * d.y) / scale;
                                const auto fine = sample(vec2(p.x, p.z) + d / scale);
                                level.error = std::max(level.error, std::abs(y - fine.x));
                            };
                            const auto delta = [&](vec3 v) { return vec2(v.x - p.x, v.z - p.z) * scale; };
                            const auto u = delta(q), v = delta(r);
                            for (auto edge : {u, v})
                                for (float end : {edge.x, edge.y, edge.x + edge.y})
                                    for (int i = 1; i < std::abs(end); ++i)
                                        measure(edge * (float(i) / std::abs(end)));
                            // Unit-width boundary wedges have no interior grid vertices for steps 2 and 4.
                            if (stride == step)
                            {
                                for (uint32_t j = 1; j < step; ++j)
                                    measure(mix(u, v, float(j) / step));
                                if (step == 4)
                                    measure(.25f * (u + v));
                            }
                        }
                    }
                }
            return level;
        }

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
