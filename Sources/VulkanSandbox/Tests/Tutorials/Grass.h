#pragma once

#include "HeightField.h"
#include <memory>
#include "Engine/Imaging/NormalMap.h"

namespace Eugenix::Vulkan::Tutorial
{
    // One opaque tuft mesh, one material and one graph node per patch.
    struct GrassPatch
    {
        uint32_t mesh = UINT32_MAX, material{};
        uint32_t rows = 18, columns = 90, seed = 17;
        float width = 2.76f, depth = .46f, height = 1.f;

        std::shared_ptr<const HeightField> terrain;
        float maxSlope = 35.f;

        float slopeLimit() const
        {
            const float gradient = std::tan(radians(maxSlope));
            return gradient * gradient;
        }

        uint32_t count() const { return columns * rows; }
        vec2 cellSize() const { return {width / columns, depth / rows}; }
        bool operator==(const GrassPatch&) const = default;

        static constexpr uint32_t blades = 10, segments = 4;
        static constexpr uint32_t vertices = 2 * segments + 1;

        // Keep the roots, tips and UVs fixed. Generic border-locked simplification
        // cannot collapse these ribbons because every vertex is on the boundary.
        static void indices(std::vector<uint32_t>& out, uint32_t base, uint32_t step)
        {
            for (uint32_t blade = 0; blade < blades; ++blade, base += vertices)
                for (uint32_t row = 0; row < segments; row += step)
                {
                    const auto a = base + row * 2, b = a + step * 2;
                    out.insert(out.end(), {a, a + 1, b});
                    if (row + step < segments)
                        out.insert(out.end(), {b, a + 1, b + 1});
                }
        }

        static Geometry::MeshData tuft()
        {
            Geometry::MeshData mesh;
            for (uint32_t blade = 0; blade < blades; ++blade)
            {
                const float angle = 2.399963f * blade;
                const float age = (blade + .5f) / blades;
                const float length = .17f - .06f * age + .015f * std::sin(7.f * angle);
                const float reach = .012f + .055f * age;
                const vec3 radial(std::cos(angle), 0.f, std::sin(angle));
                const vec3 side(-radial.z, 0.f, radial.x);
                for (uint32_t row = 0; row <= segments; ++row)
                {
                    const float t = float(row) / segments;
                    const auto center = radial * (.014f * age + reach * t * t) + vec3(0, length * t, 0);
                    const auto tangent = radial * (2.f * reach * t) + vec3(0, length, 0);
                    const auto normal = normalize(cross(side, tangent));
                    const float radius = (.003f + .001f * age) * (1.f - t * t);
                    const int edge = row == segments ? 0 : 1;
                    for (int k = -edge; k <= edge; k += 2)
                    {
                        const vec2 uv((blade + .5f + .4f * k) / blades, t);
                        mesh.vertices.push_back({center + side * (k * radius), normal, uv, {}});
                    }
                }
            }
            indices(mesh.indices, 0, 1);
            return mesh;
        }

        static Imaging::ImageData albedo()
        {
            constexpr int size = 256;
            return Imaging::GenerateRgba8<size>([](int x, int y)
            {
                const float u = (x + .5f) * blades / size, v = (y + .5f) / size;
                const float tint = .5f + .5f * std::sin(std::floor(u) * 17.f);
                const float rib = 1.f - smoothstep(.01f, .12f, std::abs(fract(u) - .5f));
                const auto tip = mix(vec3(.21f, .42f, .23f), vec3(.53f, .61f, .26f), tint);
                auto color = mix(vec3(.055f, .115f, .06f), tip, v);
                color *= 1.f + .08f * std::sin(48.f * u) + .1f * rib;
                auto rgba = Imaging::Opaque(color);
                rgba[3] = Imaging::Unorm8(.16f + .55f * (1.f - v) + .18f * rib);
                return rgba;
            });
        }

        // Match BistroGltfGrass.comp for direct draws, probe captures and local shadows.
        static uint32_t scatter(uint32_t bits)
        {
            bits ^= bits >> 16;
            bits *= 0x7feb352du;
            bits ^= bits >> 15;
            bits *= 0x846ca68bu;
            return bits ^ (bits >> 16);
        }

        template<class Transform>
        void append(std::vector<Transform>& list, const Transform& root, const HeightField* surface) const
        {
            const mat3 normal(vec3(root.normalX), vec3(root.normalY), root.normalZ);
            constexpr float q = .70710678f;
            const vec2 axes[] = {{1,0}, {q,q}, {0,1}, {-q,q}, {-1,0}, {-q,-q}, {0,-1}, {q,-q}};
            const float limit = slopeLimit();
            // The gallery opens towards +Z. Draw near rows first, keeping the seed per cell.
            for (uint32_t i = 0; i < count(); ++i)
            {
                const uint32_t id = count() - 1 - i;
                const auto bits = scatter(id + seed * 65537u);
                const vec2 jitter = (vec2(bits & 255u, (bits >> 8) & 255u) + .5f) / 256.f;
                const vec2 cell(id % columns, id / columns);
                const auto offset = (cell + jitter - .5f * vec2(columns, rows)) * cellSize();
                const auto axis = axes[(bits >> 16) & 7u];
                const float w = .75f + float((bits >> 19) & 31u) / 64.f;
                const float h = (.625f + float(bits >> 24) * (10.f / 4096.f)) * height;
                const vec3 x(axis.x, 0, axis.y), z(-axis.y, 0, axis.x);

                float elevation = 0.f;
                vec3 up(0, 1, 0), baseX = x, baseZ = z;
                if (surface)
                {
                    const auto plane = surface->sample(offset);
                    const float chance = float(scatter(bits ^ 0xa53c91edu) >> 8) * (1.f / 16777216.f);
                    if (plane.y * plane.y + plane.z * plane.z > limit || chance >= plane.w)
                        continue;

                    elevation = plane.x;
                    baseX.y = x.x * plane.y + x.z * plane.z;
                    baseZ.y = z.x * plane.y + z.z * plane.z;
                    up = {-plane.y, 1, -plane.z};
                }

                auto& t = list.emplace_back(root);
                t.world[0] = root.world * vec4(baseX * w, 0);
                t.world[1] *= h;
                t.world[2] = root.world * vec4(baseZ * w, 0);
                t.world[3] = root.world * vec4(offset.x, elevation, offset.y, 1);
                t.normalX = vec4(normal * (x / w), root.normalX.w);
                t.normalY = vec4((normal * up) / h, root.normalY.w);
                t.normalZ = normal * (z / w);
                t.bend.x *= h;
                t.bend.y *= h;
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
