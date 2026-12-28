#pragma once

#include "ProbeRoom.h"

namespace Eugenix::Vulkan::Tutorial
{
    struct Terrain
    {
        fs::path file;
        float height = 1.f;
        bool showLod{};
        uint32_t mesh = UINT32_MAX;
        size_t material{};
        std::vector<HeightField::Chunk> chunks;
        std::shared_ptr<HeightField> field;

        // A winding trail between two ridges. Imported maps supply the entire surface.
        static float trail(vec2 p)
        {
            return std::abs(p.x - .38f * std::sin(2.6f * p.y) - .16f * std::sin(5.f * p.y + .5f));
        }

        static float hills(vec2 p)
        {
            const float x = p.x, z = p.y;
            const auto peak = [&](float cx, float cz, float width)
            {
                const vec2 d = p - vec2(cx, cz);
                return std::exp(-dot(d, d) * width);
            };
            const float rolling = .045f * std::sin(4.f * x + 3.f * z) * std::cos(5.f * z - x)
                                + .011f * std::sin(11.f * x + 2.f * z) * std::cos(15.f * z)
                                + .004f * std::sin(29.f * x - 17.f * z);
            return -.22f + .72f * peak(-1.16f, -1.15f, 2.4f) + .58f * peak(.98f, -1.47f, 2.1f)
                   + .36f * peak(.95f, .52f, 3.8f) + .28f * peak(-1.44f, .87f, 3.3f)
                   + rolling - .035f * (1.f - smoothstep(.08f, .26f, trail(p)));
        }

        // Resample the red channel as linear data. The first row is the -Z edge.
        static float decode(const Assets::ImageData& map, vec2 uv)
        {
            const auto p = uv * vec2(map.width - 1, map.height - 1);
            const int x = std::min(int(p.x), map.width - 2), y = std::min(int(p.y), map.height - 2);
            const auto at = [&](int i, int j)
            {
                return float(map.pixels[(size_t(j) * map.width + i) * map.channels]) / 255.f;
            };
            return mix(mix(at(x, y), at(x + 1, y), p.x - x),
                       mix(at(x, y + 1), at(x + 1, y + 1), p.x - x), p.y - y) - .5f;
        }

        Result<Geometry::MeshData> build(bool subject)
        {
            Assets::ImageData image;
            if (!file.empty())
            {
                auto source = Assets::LoadImage(file);
                if (!source)
                    return fail(ErrorKind::Asset, source.error());
                if (source->width < 2 || source->height < 2)
                    return fail(ErrorKind::Asset, "Terrain heightmap must be at least 2x2");
                image = std::move(*source);
            }

            constexpr auto n = HeightField::cells;
            constexpr float extent = HeightField::extent;
            constexpr float scale = HeightField::scale;
            Geometry::MeshData data;
            field = std::make_shared<HeightField>();
            field->planes.reserve(2 * n * n);
            data.vertices.reserve((n + 1) * (n + 1));
            for (uint32_t z = 0; z <= n; ++z)
                for (uint32_t x = 0; x <= n; ++x)
                {
                    const auto uv = vec2(x, z) / float(n);
                    const auto p = (uv * 2.f - 1.f) * extent;
                    const float h = height * (file.empty() ? hills(p) : decode(image, uv));
                    data.vertices.push_back({{p.x, h, p.y}, vec3(0), uv, {}});
                }

            // Same diagonal as Sandbox::Heightmap. The two planes meet on b--c.
            const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c)
            {
                const auto p = data.vertices[a].position;
                const auto q = data.vertices[b].position;
                const auto r = data.vertices[c].position;
                const auto normal = cross(q - p, r - p);
                for (auto index : {a, b, c})
                    data.vertices[index].normal += normal;

                const auto center = (p + q + r) / 3.f;
                const vec2 xz(center.x, center.z);
                float cover = file.empty() ? smoothstep(.11f, .21f, trail(xz)) : 1.f;
                if (subject)
                    cover *= smoothstep(.28f, .41f, length(xz));
                field->planes.emplace_back(p.y, -normal.x * scale * scale, -normal.z * scale * scale, cover);
            };
            for (uint32_t z = 0; z < n; ++z)
                for (uint32_t x = 0; x < n; ++x)
                {
                    const auto a = z * (n + 1) + x, b = a + n + 1;
                    triangle(a, b, a + 1);
                    triangle(b + 1, a + 1, b);
                }
            for (auto& vertex : data.vertices)
                vertex.normal = normalize(vertex.normal);
            return data;
        }

        static float noise(vec2 p)
        {
            const auto corner = [](int x, int z)
            {
                const auto bits = GrassPatch::scatter(uint32_t(x) * 65537u + uint32_t(z));
                return float(bits >> 8) * (1.f / 16777216.f) - .5f;
            };
            const int x = int(std::floor(p.x)), z = int(std::floor(p.y));
            const auto f = smoothstep(vec2(0), vec2(1), fract(p));
            return mix(mix(corner(x, z), corner(x + 1, z), f.x),
                       mix(corner(x, z + 1), corner(x + 1, z + 1), f.x), f.y);
        }

        SceneRenderer::Ground surface() const
        {
            constexpr int size = 512;
            std::vector<float> bumps(size * size);
            SceneRenderer::Ground maps{mesh, material, chunks};
            maps.albedo = Imaging::GenerateRgba8<size>([&](int x, int y)
            {
                const auto p = ((vec2(x, y) + .5f) * (2.f / size) - 1.f) * HeightField::extent;
                const auto plane = field->sample(p);
                const float gradient = length(vec2(plane.y, plane.z));
                const float grain = float(GrassPatch::scatter(y * size + x) & 255u) / 255.f - .5f;
                const float mottling = noise(p * 4.f);
                const float strata = noise(p * vec2(8.f, 14.f) + 2.f * mottling);
                const float gravel = noise(p * 47.f);
                const float cracks = 1.f - smoothstep(.015f, .11f, std::abs(strata + .28f * gravel));
                const float rock = smoothstep(.42f, .83f, gradient + .23f * gravel + .28f * mottling);
                const auto turf = mix(vec3(.16f, .23f, .105f), vec3(.38f, .42f, .18f), mottling + .5f);
                const auto soil = mix(vec3(.415f, .337f, .26f), turf, plane.w);
                const auto stone = vec3(.31f, .305f, .29f) + .10f * strata - .072f * cracks;
                const auto color = mix(soil, stone, rock);
                // Only small-scale relief belongs in the normal map. Large slopes come from the mesh.
                bumps[y * size + x] = (.4f * grain + .9f * gravel + rock * (2.f * strata - .6f * cracks)) / size;
                return Imaging::Opaque(color * (1.f + .22f * grain + .27f * gravel + .24f * mottling));
            });
            maps.normal = Imaging::CreateNormalMap<size>([&](float u, float v)
            {
                const int x = std::clamp(int(u * size), 0, size - 1);
                const int y = std::clamp(int(v * size), 0, size - 1);
                return bumps[y * size + x];
            }, [](float, float) -> uint8_t { return 255; });
            return maps;
        }

        Result<> populate(Assets::Gltf::Scene& scene, const mat4& fit, float halfHeight,
                          GrassPatch* grass, bool plants, RoomMaterials& slots)
        {
            Geometry::MeshData ground;
            const bool subject = !scene.instances.empty();
            EX_ASSIGN(ground, build(subject));
            if (subject)
            {
                const float y = field->sample(vec2(0)).x + .24f * halfHeight;
                const auto model = scale(translate(mat4(1), vec3(0, y, 0)), vec3(.24f)) * fit;
                for (auto& node : scene.nodes)
                    node.parent = node.parent ? *node.parent + 1 : 0;
                for (auto& instance : scene.instances)
                    ++instance.node;
                scene.nodes.insert(scene.nodes.begin(), {"Subject", std::nullopt, model, model});
            }

            const auto surface = scene.nodes.size();
            mesh = uint32_t(scene.meshes.size());
            material = scene.materials.size();
            // Normals and UVs have already been computed on the continuous grid.
            // Copy complete border vertices and keep every chunk on the same transform.
            constexpr auto side = HeightField::chunkSide, pitch = HeightField::cells + 1;
            field->planes.resize(HeightField::finePlanes * 5 / 2);
            chunks.clear();
            chunks.reserve(HeightField::chunkCount);
            for (uint32_t z = 0; z < HeightField::cells; z += side)
                for (uint32_t x = 0; x < HeightField::cells; x += side)
                {
                    scene.instances.push_back({surface, scene.meshes.size(), material});
                    auto& part = scene.meshes.emplace_back();
                    part.vertices.reserve((side + 1) * (side + 1));
                    part.indices.reserve(6 * side * side);
                    for (uint32_t j = 0; j <= side; ++j)
                    {
                        const auto row = ground.vertices.begin() + (z + j) * pitch + x;
                        part.vertices.insert(part.vertices.end(), row, row + side + 1);
                        if (j == side)
                            break;
                        for (uint32_t i = 0; i < side; ++i)
                        {
                            const auto a = j * (side + 1) + i, b = a + side + 1;
                            part.indices.insert(part.indices.end(), {a, b, a + 1, b + 1, a + 1, b});
                        }
                    }
                    auto& lods = chunks.emplace_back();
                    lods[0] = field->simplify(part, x, z, 2);
                    lods[1] = field->simplify(part, x, z, 4);
                    lods[1].error = std::max(lods[0].error, lods[1].error);
                }
            auto& soil = scene.materials.emplace_back();
            soil.metallic = 0.f;
            soil.baseColor.repeat = soil.normal.repeat = false;
            scene.nodes.push_back({"Terrain", std::nullopt, mat4(1), mat4(1)});

            if (grass)
            {
                if (!grass->terrain)
                    grass->rows *= 4;
                grass->terrain = field;
                grass->width = grass->depth = 2.f * HeightField::extent;
                grass->columns = grass->rows;
                grass->mesh = uint32_t(scene.meshes.size());
                grass->material = uint32_t(scene.materials.size());
                scene.meshes.push_back(GrassPatch::tuft());
                scene.materials.emplace_back().metallic = 0.f;
                scene.instances.push_back({scene.nodes.size(), grass->mesh, grass->material});
                scene.nodes.push_back({"Grass", surface, mat4(1), mat4(1)});
            }
            if (plants)
            {
                const auto leaves = scene.meshes.size();
                scene.meshes.push_back(makeFoliage());
                slots.foliage = scene.materials.size();
                scene.materials.emplace_back().metallic = 0.f;
                for (const vec2 p : {vec2(-.85f, .53f), vec2(1.19f, .27f), vec2(-.73f, -1.25f),
                                     vec2(.93f, -.91f), vec2(-1.46f, -.45f), vec2(.81f, 1.21f)})
                {
                    const auto root = translate(mat4(1), vec3(p.x, field->sample(p).x - .015f, p.y));
                    const auto model = scale(rotate(root, p.x * 5.f, vec3(0, 1, 0)), vec3(.48f + .17f * p.y));
                    scene.instances.push_back({scene.nodes.size(), leaves, *slots.foliage});
                    scene.nodes.push_back({"Foliage", surface, model, model});
                }
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
