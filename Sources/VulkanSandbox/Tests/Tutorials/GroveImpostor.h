#pragma once

#include "Grove.h"
#include <cfloat>

namespace Eugenix::Vulkan::Tutorial
{
    // One orthographic cutout per direction. The camera and depth passes use
    // the same frame and material, while shadow passes keep the original mesh.
    struct GroveImpostor
    {
        static constexpr int tile = 128, side = 4, size = tile * side;
        Imaging::ImageData albedo{size, size, 4}, normals{size, size, 4};

        static float radius(const Math::BoundingBox& bounds)
        {
            // Centre on the trunk, allowing for asymmetric branch tips and a mip gutter.
            const auto corner = bounds.extents + abs(vec3(bounds.center.x, 0, bounds.center.z));
            return 1.12f * length(corner);
        }

        // Same order and handedness as groveFrame() in BistroGltfTransform.glsl.
        static mat3 frame(int index)
        {
            const bool upper = index >= 8;
            const float a = 6.283185307f * (upper ? (index - 8) / 6.f : index / 8.f);
            const vec3 front = index >= 14 ? vec3(0, index == 14 ? 1.f : -1.f, 0) :
                               normalize(vec3(std::sin(a), upper ? 1.f : 0.f, std::cos(a)));
            const vec3 right = index >= 14 ? vec3(1, 0, 0) : vec3(std::cos(a), 0, -std::sin(a));
            return {right, cross(front, right), front};
        }

        // Rasterise the actual LOD0 triangles once at load time. Test branch
        // coverage before Z so holes expose the foliage in the next layer.
        void bake(const Geometry::MeshData& mesh, const Math::BoundingBox& bounds,
                  const Imaging::ImageData& source)
        {
            constexpr int samples = 2, width = samples * tile;
            struct Sample
            {
                float depth = -FLT_MAX;
                vec3 rgb{}, normal{};
            };
            std::vector<Sample> buffer(width * width);
            std::vector<vec3> projected(mesh.vertices.size());
            albedo.pixels.resize(size * size * 4);
            normals.pixels.resize(size * size * 4);
            const vec3 center(0, bounds.center.y, 0);
            const float scale = .5f * width / radius(bounds);
            for (int view = 0; view < side * side; ++view)
            {
                const auto basis = transpose(frame(view));
                std::fill(buffer.begin(), buffer.end(), Sample{});
                for (size_t i = 0; i < mesh.vertices.size(); ++i)
                    projected[i] = basis * (mesh.vertices[i].position - center) * scale + vec3(.5f * width);
                const auto det = [](vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; };
                for (size_t i = 0; i < mesh.indices.size(); i += 3)
                {
                    const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
                    const vec2 p(projected[a]), q(projected[b]), r(projected[c]);
                    const float area = det(q - p, r - p);
                    if (std::abs(area) < 1e-6f)
                        continue;
                    const auto lo = glm::ivec2(max(vec2(0), min(p, min(q, r))));
                    const auto hi = glm::ivec2(min(vec2(width - 1), max(p, max(q, r))));
                    const auto& v = mesh.vertices;
                    for (int y = lo.y; y <= hi.y; ++y)
                        for (int x = lo.x; x <= hi.x; ++x)
                        {
                            const vec2 d = vec2(x, y) + .5f - p;
                            const float j = det(d, r - p) / area, k = det(q - p, d) / area, h = 1.f - j - k;
                            if (min(h, min(j, k)) < 0.f)
                                continue;
                            auto& sample = buffer[y * width + x];
                            const float z = h * projected[a].z + j * projected[b].z + k * projected[c].z;
                            if (z <= sample.depth)
                                continue;
                            const auto uv = h * v[a].uv + j * v[b].uv + k * v[c].uv;
                            const int u = std::clamp(int(uv.x * source.width), 0, source.width - 1);
                            const int row = std::clamp(int(uv.y * source.height), 0, source.height - 1);
                            const auto* texel = &source.pixels[(row * source.width + u) * 4];
                            if (!texel[3])
                                continue;
                            const auto n = basis * (h * v[a].normal + j * v[b].normal + k * v[c].normal);
                            sample = {z, vec3(texel[0], texel[1], texel[2]) / 255.f, n.z < 0 ? -n : n};
                        }
                }

                for (int y = 0; y < tile; ++y)
                    for (int x = 0; x < tile; ++x)
                    {
                        vec3 rgb(0), n(0);
                        int hits = 0;
                        for (int j = 0; j < samples; ++j)
                            for (int k = 0; k < samples; ++k)
                            {
                                const auto& s = buffer[(y * samples + j) * width + x * samples + k];
                                if (s.depth == -FLT_MAX)
                                    continue;
                                ++hits;
                                rgb += s.rgb;
                                n += s.normal;
                            }
                        const int pixel = (view / side * tile + y) * size + view % side * tile + x;
                        auto color = Imaging::Opaque(hits ? rgb / float(hits) : vec3(.15f, .29f, .12f));
                        color[3] = uint8_t(255 * hits / (samples * samples));
                        n = dot(n, n) > 1e-8f ? normalize(n) : vec3(0, 0, 1);
                        auto normal = Imaging::Opaque(.5f + .5f * n);
                        normal[3] = Imaging::Unorm8(dot(vec2(n), vec2(n)));
                        std::copy(color.begin(), color.end(), albedo.pixels.begin() + pixel * 4);
                        std::copy(normal.begin(), normal.end(), normals.pixels.begin() + pixel * 4);
                    }
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
