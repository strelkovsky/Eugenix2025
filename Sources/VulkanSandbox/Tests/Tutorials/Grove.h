#pragma once

#include "Grass.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Each species shares one indexed mesh, one cutout atlas and two coarser
    // index ranges. The graph supplies only a transform per planted instance.
    struct Grove
    {
        struct Species
        {
            uint32_t limit{}, planted{};
            uint32_t mesh = UINT32_MAX, material = UINT32_MAX;
            HeightField::Chunk levels;
        };

        Species trees{35}, bushes{96};
        uint32_t seed = 41;
        float impostorPixels{};

        static float random01(uint32_t key)
        {
            return float(GrassPatch::scatter(key) >> 8) * (1.f / 16777216.f);
        }

        // A small bark strip and one spray, with alpha reserved for coverage.
        // Leave the colour under cutouts green to avoid dark mip fringes.
        static Imaging::ImageData atlas(bool tree)
        {
            constexpr int size = 256;
            return Imaging::GenerateRgba8<size>([tree](int x, int y)
            {
                const float u = (x + .5f) / size, v = (y + .5f) / size;
                const float grain = random01(y * size + x) - .5f;
                if (u < .125f)
                {
                    const float ridge = std::sin(390.f * u + 2.5f * std::sin(12.f * v + 80.f * u));
                    return Imaging::Opaque(vec3(.32f, .20f, .115f) * (.95f + .18f * ridge + .16f * grain));
                }

                const float side = (u - .5625f) / .425f;
                const float d = std::abs(side);
                const float taper = std::sqrt(1.f - v);
                const float row = (tree ? 10.f : 6.f) * (v - d * (tree ? .285f : .19f)) + (side < 0.f ? .4f : 0.f);
                const float rib = fract(row) - .5f;
                const float reach = taper * (.83f + .16f * std::sin(17.f * floor(row)));
                const float span = d / std::max(.01f, reach);
                const float vein = std::abs(rib + .12f * std::sin(span * 5.f));
                // Separate the side shoots and feather their edges with short needles.
                const float needles = fract(16.f * span - 1.8f * vein);
                const float fringe = .135f * (1.f - std::abs(2.f * needles - 1.f)) + .065f * grain;
                const bool blade = tree ? span < 1.f && vein < .37f - .22f * span + fringe :
                    (span - .53f) * (span - .53f) + .98f * vein * vein < .234f;
                const bool stem = d < (tree ? .033f : .067f) * (1.f - .8f * v);
                const auto base = tree ? vec3(.05f, .14f, .135f) : vec3(.16f, .24f, .045f);
                const auto tip = tree ? vec3(.26f, .435f, .31f) : vec3(.52f, .62f, .19f);
                auto color = mix(base, tip, clamp(.64f * v + .44f * d + .09f * grain, 0.f, 1.f));
                color *= 1.f + .14f * std::cos(row * 6.283185f);
                if (tree)
                    color *= .79f + .47f * needles + .18f * grain;
                auto pixel = Imaging::Opaque(stem ? mix(color, vec3(.31f, .20f, .08f), 1.f - v) : color);
                pixel[3] = stem || (blade && v > .11f * d) ? 255 : 0;
                return pixel;
            });
        }

        static Geometry::MeshData makeMesh(Species& species, bool tree)
        {
            Geometry::MeshData mesh;
            auto& levels = species.levels;
            levels = {};
            levels[0].error = tree ? .010f : .005f;
            levels[1].error = tree ? .026f : .014f;
            const auto strip = [&](uint32_t start, uint32_t step, std::vector<uint32_t>& out)
            {
                for (uint32_t j = 0; j < 4; j += step)
                {
                    const auto a = start + j * 2, b = a + step * 2;
                    out.insert(out.end(), {a, a + 1, b, b, a + 1, b + 1});
                }
            };

            // Embed the tapered trunk slightly below the root. Keep it intact
            // on all levels, including the thin leader at the crown.
            const float top = tree ? .96f : .38f;
            const float radius = tree ? .026f : .023f;
            for (uint32_t k = 0; k <= 8; ++k)
            {
                const float a = float(k % 8) * .78539816f;
                const vec3 radial(std::cos(a), 0, std::sin(a));
                const float u = .025f + .009f * k;
                mesh.vertices.push_back({radius * radial + vec3(0, -.055f, 0), radial, {u, 0.f}, {}});
                mesh.vertices.push_back({.004f * radial + vec3(0, top, 0), radial, {u, 1.f}, {}});
                if (k)
                {
                    const auto i = (k - 1) * 2;
                    mesh.indices.insert(mesh.indices.end(), {i, i + 1, i + 2, i + 2, i + 1, i + 3});
                }
            }
            for (auto& level : levels)
                level.indices = mesh.indices;

            // Interleaved tilted sprays give volume from above and in profile.
            // Retain every branch tip and root when reducing the curve resolution.
            const int tiers = tree ? 14 : 5;
            constexpr int sprays = 13;
            for (int layer = 0; layer < tiers; ++layer)
            {
                const float h = float(layer) / (tiers - 1);
                for (int j = 0; j < sprays; ++j)
                {
                    const auto key = uint32_t(layer * sprays + j);
                    const float angle = 2.4f * layer + 6.283185f * (j + .55f * random01(key)) / sprays;
                    const vec3 axis(std::cos(angle), 0, std::sin(angle)), up(0, 1, 0);
                    const float tilt = (random01(key + 251) - .5f) * (tree ? 2.45f : 1.65f);
                    const auto side = std::cos(tilt) * cross(axis, up) + std::sin(tilt) * up;
                    const float length = (.72f + .48f * random01(key + 527)) *
                                         (tree ? .295f - .246f * h : .43f - .34f * h);
                    const float width = tree ? .45f * length : .145f;
                    const float root = tree ? .235f + .69f * h + .056f * (random01(key + 317) - .5f) :
                                              .04f + .16f * h;
                    const float rise = tree ? -.094f + .17f * h + .085f * (random01(key + 907) - .5f) :
                                              .15f + .23f * h;
                    const float arch = (tree ? .018f : .07f) * (1.f - .6f * h);
                    const auto start = uint32_t(mesh.vertices.size());
                    for (int row = 0; row <= 4; ++row)
                    {
                        const float t = .25f * row;
                        const auto center = axis * (length * t) + up * (root + rise * t + arch * 4.f * t * (1.f - t));
                        const auto tangent = axis * length + up * (rise + 4.f * arch * (1.f - 2.f * t));
                        const auto n = normalize(cross(side, tangent));
                        mesh.vertices.push_back({center - side * width, n, {.1375f, t}, {}});
                        mesh.vertices.push_back({center + side * width, n, {.9875f, t}, {}});
                    }
                    strip(start, 1, mesh.indices);
                    strip(start, 2, levels[0].indices);
                    strip(start, 4, levels[1].indices);
                }
            }
            return mesh;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
