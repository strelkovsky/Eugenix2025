#pragma once

#include "ProbeRoom.h"
#include "TerrainHorizon.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace Biomes
    {
        using uint = uint32_t;
        using glm::ivec2;
        using glm::floor;
        using glm::fract;
        using glm::mix;
        using glm::smoothstep;
        using glm::clamp;
        using glm::max;

#define BIOME_FN inline
#include "../../Shaders/GfxBenchmark/BistroGltfBiomes.glsl"
    }

    struct Terrain
    {
        fs::path file, splatFile, detailFile;
        Imaging::ImageData splat, detail;
        float height = 1.f;
        bool showLod{}, clearing{}, streaming{}, horizon{};
        bool forest{};
        static constexpr int forestRadius = 5, forestSide = forestRadius * 2 + 1;
        static constexpr int forestPatches = forestSide * forestSide - 9;
        uint32_t forestMesh = UINT32_MAX;
        size_t forestNode{};
        uint32_t waterMesh = UINT32_MAX;
        size_t waterMaterial{}, waterNode{};
        size_t horizonNode{};
        uint32_t horizonMesh = UINT32_MAX;
        uint32_t streamSeed = 17;
        std::shared_ptr<Assets::ImageData> sourceHeight;
        std::array<size_t, 9> pageNodes{}, plantNodes{};
        HeightField::Shading shading;
        std::optional<Grove> grove;
        uint32_t mesh = UINT32_MAX;
        size_t material{};
        std::vector<HeightField::Chunk> chunks;
        std::shared_ptr<HeightField> field;

        vec4 biome(vec2 worldXZ, float elevation, float gradient2) const
        {
            const float slope = 1.f - 1.f / std::sqrt(1.f + gradient2);
            return Biomes::biomeWeights(worldXZ, elevation, slope, shading.climate);
        }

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

        // The grass uses triangle centres, the material samples at texel centres.
        float coverage(vec2 p) const
        {
            float mask = file.empty() ? smoothstep(.11f, .21f, trail(p)) : 1.f;
            if (streaming)
                mask = 1.f;
            return clearing ? mask * smoothstep(.28f, .41f, length(p)) : mask;
        }

        // Store premultiplied weights so transparent texels cannot bleed into
        // painted neighbours through linear filtering or a coarse mip.
        Result<Imaging::ImageData> loadSplat() const
        {
            if (splatFile.empty())
                return Imaging::ImageData{};
            if (splatFile == "demo")
            {
                return Imaging::GenerateRgba8<512>([](int x, int y)
                {
                    const auto p = (vec2(x, y) + .5f) * (2.f * HeightField::extent / 512.f) - HeightField::extent;
                    const float edge = .06f * noise(p * 9.f) + .018f * noise(p * 44.f);
                    const float bank = std::abs(p.x - .83f + .38f * std::sin(2.7f * p.y)) + edge;
                    const float path = 1.f - smoothstep(.095f, .22f, bank);
                    const float ledge = 1.f - smoothstep(.21f, .42f, length((p - vec2(-.82f, .49f)) *
                                                                          vec2(.69f, 1.6f)) + edge);
                    const float moss = 1.f - smoothstep(.20f, .41f, length(p - vec2(-.65f, -.61f)) + edge);
                    return Imaging::Rgba8{Imaging::Unorm8(moss), Imaging::Unorm8(path), Imaging::Unorm8(ledge),
                                          Imaging::Unorm8(moss + path + ledge)};
                });
            }

            auto source = Assets::LoadImage(splatFile);
            if (!source)
                return fail(ErrorKind::Asset, source.error());
            if (source->channels < 3)
                return fail(ErrorKind::Asset, "Terrain splat map requires RGB or RGBA");
            Imaging::ImageData map{source->width, source->height, 4};
            map.pixels.resize(size_t(map.width) * map.height * 4);
            for (size_t i = 0; i < map.pixels.size() / 4; ++i)
            {
                const auto* rgb = source->pixels.get() + i * source->channels;
                const int sum = rgb[0] + rgb[1] + rgb[2];
                if (!sum)
                    continue; // Black leaves automatic blending intact, even in an RGB file.
                const int alpha = source->channels == 4 ? rgb[3] : 255;
                // Round cumulative weights to keep R + G + B exactly equal to alpha.
                const int red = (rgb[0] * alpha + sum / 2) / sum;
                const int rg = ((rgb[0] + rgb[1]) * alpha + sum / 2) / sum;
                map.pixels[i * 4] = uint8_t(red);
                map.pixels[i * 4 + 1] = uint8_t(rg - red);
                map.pixels[i * 4 + 2] = uint8_t(alpha - rg);
                map.pixels[i * 4 + 3] = uint8_t(alpha);
            }
            return map;
        }

        // Match a clamped, linear level-zero texture fetch at each planting triangle.
        float planting(vec2 p) const
        {
            if (splat.pixels.empty())
                return coverage(p);
            const auto texel = (p / (2.f * HeightField::extent) + .5f) * vec2(splat.width, splat.height) - .5f;
            const auto base = glm::ivec2(floor(texel));
            const auto f = fract(texel);
            const auto at = [&](int x, int y)
            {
                const auto col = std::clamp(base.x + x, 0, splat.width - 1);
                const auto row = std::clamp(base.y + y, 0, splat.height - 1);
                const auto* c = splat.pixels.data() + 4 * (size_t(row) * splat.width + col);
                return vec4(c[0], c[1], c[2], c[3]) / 255.f;
            };
            const auto w = mix(mix(at(0, 0), at(1, 0), f.x), mix(at(0, 1), at(1, 1), f.x), f.y);
            const float sum = w.r + w.g + w.b;
            if (sum <= 0.f)
                return coverage(p);
            const float grass = w.r / sum * (clearing ? smoothstep(.28f, .41f, length(p)) : 1.f);
            return mix(coverage(p), grass, w.a);
        }

        Result<Geometry::MeshData> build(bool subject)
        {
            clearing = subject;
            EX_ASSIGN(splat, loadSplat());
            EX_ASSIGN(detail, loadDetail());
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

            if (streaming && image.pixels)
                sourceHeight = std::make_shared<Assets::ImageData>(std::move(image));
            return grid({}, streaming ? sourceHeight.get() : &image);
        }

        float streamHeight(vec2 world, vec2 p, const Assets::ImageData* image) const
        {
            const auto key = GrassPatch::scatter(streamSeed);
            const auto q = world + vec2(key & 255u, (key >> 8) & 255u);
            float y = .94f * noise(q * .37f) + .43f * noise(q * .83f) +
                      .125f * noise(q * 2.13f) + .035f * noise(q * 5.41f);
            if (image)
            {
                const float edge = HeightField::extent - std::max(std::abs(p.x), std::abs(p.y));
                if (edge > .08f)
                    y = mix(y, decode(*image, p / (2.f * HeightField::extent) + .5f), smoothstep(.08f, .48f, edge));
            }
            // Broad ridges are anchored in the world. The same mountain can
            // become a detailed page as the camera travels away from spawn.
            if (horizon)
            {
                const float range = smoothstep(9.f, 19.f, length(world));
                const float ridge = 1.f - clamp(2.6f * std::abs(noise(q * .084f) + .32f * noise(q * .21f)), 0.f, 1.f);
                y += range * (2.7f * ridge * ridge + .65f * noise(q * .12f));
            }
            return height * y;
        }

        // Integer tile origins and a one-cell halo give adjacent pages the same
        // samples and central differences, including at negative coordinates.
        Geometry::MeshData grid(glm::ivec2 cell, const Assets::ImageData* image)
        {
            constexpr auto n = HeightField::cells;
            constexpr float extent = HeightField::extent;
            constexpr float scale = HeightField::scale;
            const vec2 origin = vec2(cell) * (2.f * extent);
            const auto elevation = [&](vec2 p)
            {
                const vec2 uv = p / (2.f * extent) + .5f;
                if (!streaming)
                    return height * (file.empty() ? hills(p) : decode(*image, uv));

                return streamHeight(origin + p, p, image);
            };
            Geometry::MeshData data;
            field = std::make_shared<HeightField>();
            field->planes.reserve(2 * n * n);
            data.vertices.reserve((n + 1) * (n + 1));
            for (uint32_t z = 0; z <= n; ++z)
                for (uint32_t x = 0; x <= n; ++x)
                {
                    const auto uv = vec2(x, z) / float(n);
                    const auto p = (uv * 2.f - 1.f) * extent;
                    const float h = elevation(p);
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
                field->planes.emplace_back(p.y, -normal.x * scale * scale, -normal.z * scale * scale, planting(xz));
                if (shading.climate.w > 0.f)
                {
                    // Both grass scatter paths read this density from the same triangle.
                    auto& plane = field->planes.back();
                    const auto w = biome(origin + xz, center.y, plane.y * plane.y + plane.z * plane.z);
                    plane.w *= .18f * w.x + w.y + .38f * w.z;
                    if (shading.water.y > 0.f)
                    {
                        const float low = std::min({p.y, q.y, r.y}) - shading.water.x;
                        plane.w *= smoothstep(.08f, .75f, low / shading.water.y);
                    }
                }
            };
            for (uint32_t z = 0; z < n; ++z)
                for (uint32_t x = 0; x < n; ++x)
                {
                    const auto a = z * (n + 1) + x, b = a + n + 1;
                    triangle(a, b, a + 1);
                    triangle(b + 1, a + 1, b);
                }
            for (auto& vertex : data.vertices)
            {
                if (streaming)
                {
                    const vec2 p(vertex.position.x, vertex.position.z);
                    if (std::abs(p.x) == extent || std::abs(p.y) == extent)
                    {
                        const vec2 dx(1.f / scale, 0), dz(0, 1.f / scale);
                        vertex.normal = {elevation(p - dx) - elevation(p + dx), 2.f / scale,
                                         elevation(p - dz) - elevation(p + dz)};
                    }
                }
                vertex.normal = normalize(vertex.normal);
            }
            return data;
        }

        static float noise(vec2 p, glm::ivec2 period = glm::ivec2(0))
        {
            const auto corner = [period](int x, int z)
            {
                if (period.x)
                {
                    x = (x % period.x + period.x) % period.x;
                    z = (z % period.y + period.y) % period.y;
                }
                const auto bits = GrassPatch::scatter(uint32_t(x) * 65537u + uint32_t(z));
                return float(bits >> 8) * (1.f / 16777216.f) - .5f;
            };
            const int x = int(std::floor(p.x)), z = int(std::floor(p.y));
            const auto f = smoothstep(vec2(0), vec2(1), fract(p));
            return mix(mix(corner(x, z), corner(x + 1, z), f.x),
                       mix(corner(x, z + 1), corner(x + 1, z + 1), f.x), f.y);
        }

        // Convert a periodic height signal into slopes, neutral-centred grain
        // and a roughness modulation. A custom height map uses linear red.
        Result<Imaging::ImageData> loadDetail() const
        {
            Assets::ImageData source;
            if (!detailFile.empty())
            {
                auto image = Assets::LoadImage(detailFile);
                if (!image)
                    return fail(ErrorKind::Asset, image.error());
                if (image->width < 2 || image->height < 2)
                    return fail(ErrorKind::Asset, "Terrain detail map must be at least 2x2");
                source = std::move(*image);
            }
            const int w = source.pixels ? source.width : 128;
            const int h = source.pixels ? source.height : 128;
            std::vector<float> heights(size_t(w) * h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto i = size_t(y) * w + x;
                    if (source.pixels)
                        heights[i] = source.pixels.get()[i * source.channels] / 255.f;
                    else
                    {
                        const auto uv = (vec2(x, y) + .5f) / vec2(w, h);
                        const float grit = noise(uv * 29.f, {29, 29});
                        const float grain = float(GrassPatch::scatter(uint32_t(i)) & 255u) / 255.f - .5f;
                        heights[i] = .5f + .60f * grit + .38f * grain + .22f * noise(uv * 9.f, {9, 9});
                    }
                }
            const auto at = [&](int x, int y)
            {
                return heights[size_t((y + h) % h) * w + (x + w) % w];
            };
            Imaging::ImageData map{w, h, 4};
            map.pixels.resize(heights.size() * 4);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    auto* pixel = map.pixels.data() + (size_t(y) * w + x) * 4;
                    pixel[0] = Imaging::Unorm8(128.5f / 255.f + .36f * (at(x - 1, y) - at(x + 1, y)));
                    pixel[1] = Imaging::Unorm8(128.5f / 255.f + .36f * (at(x, y - 1) - at(x, y + 1)));
                    pixel[2] = Imaging::Unorm8(at(x, y));
                    pixel[3] = Imaging::Unorm8(1.f - at(x, y));
                }
            return map;
        }

        enum class Layer { Turf, Soil, Rock };

        // Pack two signed bump slopes, colour variation and roughness into one
        // linear sample per projection. Wrap both the noise and finite differences.
        static Imaging::ImageData tile(Layer layer)
        {
            constexpr int size = 256;
            std::vector<vec3> samples(size * size);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const vec2 p = (vec2(x, y) + .5f) / float(size);
                    const auto band = [&](int u, int v, vec2 offset = vec2(0))
                    {
                        return noise(p * vec2(u, v) + offset, {u, v});
                    };
                    const float coarse = band(5, 5);
                    const float grit = band(59, 59);
                    const float grain = float(GrassPatch::scatter(y * size + x) & 255u) / 255.f - .5f;
                    auto& s = samples[y * size + x];
                    if (layer == Layer::Turf)
                    {
                        const float blades = band(104, 35, vec2(3.f * coarse, 0));
                        const float clumps = band(23, 21) + .55f * coarse;
                        s = {.46f * blades + .20f * grain + .38f * clumps,
                             .50f + .47f * blades + .30f * grain + .51f * clumps, .88f - .12f * clumps};
                    }
                    else if (layer == Layer::Soil)
                    {
                        const float pebbles = smoothstep(.16f, .40f, grit + .12f * grain);
                        const float dust = band(15, 17) + .6f * coarse;
                        s = {.44f * pebbles + .22f * grain + .18f * dust,
                             .42f + .29f * pebbles + .23f * grain + .45f * dust, .84f - .19f * pebbles};
                    }
                    else
                    {
                        const float strata = band(6, 19, vec2(coarse, coarse * 1.6f)) + .15f * grit;
                        const float seam = 1.f - smoothstep(.012f, .085f, std::abs(strata));
                        const float ridge = band(18, 12) + .45f * grit;
                        s = {1.15f * ridge - .52f * seam + .25f * grain + .8f * strata,
                             .56f + .46f * ridge + .29f * strata + .17f * grain - .31f * seam,
                             .68f - .21f * ridge + .16f * seam};
                    }
                }
            const auto h = [&](int x, int y)
            {
                return samples[((y + size) % size) * size + (x + size) % size].x;
            };
            return Imaging::GenerateRgba8<size>([&](int x, int y)
            {
                const auto& s = samples[y * size + x];
                const vec2 slope(h(x - 1, y) - h(x + 1, y), h(x, y - 1) - h(x, y + 1));
                return Imaging::Rgba8{Imaging::Unorm8(128.5f / 255.f + .25f * slope.x),
                                      Imaging::Unorm8(128.5f / 255.f + .25f * slope.y),
                                      Imaging::Unorm8(s.y), Imaging::Unorm8(s.z)};
            });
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
                auto pixel = Imaging::Opaque(color * (1.f + .22f * grain + .27f * gravel + .24f * mottling));
                pixel[3] = Imaging::Unorm8(coverage(p)); // Opaque terrain keeps its vegetation mask in linear alpha.
                return pixel;
            });
            maps.normal = Imaging::CreateNormalMap<size>([&](float u, float v)
            {
                const int x = std::clamp(int(u * size), 0, size - 1);
                const int y = std::clamp(int(v * size), 0, size - 1);
                return bumps[y * size + x];
            }, [](float, float) -> uint8_t { return 255; });
            maps.turf = tile(Layer::Turf);
            maps.soil = tile(Layer::Soil);
            maps.rock = tile(Layer::Rock);
            maps.splat = splat.pixels.empty() ? nullptr : &splat;
            maps.detail = &detail;
            maps.horizonMesh = horizonMesh;
            maps.waterMesh = waterMesh;
            maps.forestMesh = forestMesh;
            maps.forestCount = forest ? forestPatches : 0;
            maps.pageCount = streaming ? uint32_t(pageNodes.size()) : 1u;
            if (grove)
                maps.grove = &*grove;
            return maps;
        }

        uint32_t pageSeed(glm::ivec2 cell) const
        {
            return GrassPatch::scatter(uint32_t(cell.x) * 65537u + uint32_t(cell.y) + streamSeed);
        }

        // Tree sites lie exactly on LOD2 vertices. Reconstruct the lower
        // triangle used by HeightField::sample without building a 129x129 grid.
        vec3 forestGround(glm::ivec2 cell, vec2 p) const
        {
            const vec2 origin = vec2(cell) * (2.f * HeightField::extent);
            const auto h = [&](vec2 q) { return streamHeight(origin + q, q, sourceHeight.get()); };
            constexpr float step = 1.f / HeightField::scale;
            const auto y = h(p);
            return {y, (h(p + vec2(step, 0)) - y) * HeightField::scale,
                       (h(p + vec2(0, step)) - y) * HeightField::scale};
        }

        // The coarsest grid keeps every fourth vertex at its original elevation,
        // even during morphing. Randomise the visit order, never the root position.
        template<class Place> void scatterGrove(glm::ivec2 cell, Place place, bool distant = false)
        {
            constexpr uint32_t side = HeightField::cells / 4 - 1;
            std::array<uint32_t, side * side> sites;
            const auto seed = grove->seed * 65537u + (streaming ? pageSeed(cell) : 0u);
            const vec2 origin = vec2(cell) * (2.f * HeightField::extent);
            const bool useBiomes = shading.climate.w > 0.f;
            for (uint32_t i = 0; i < sites.size(); ++i)
            {
                sites[i] = i;
                std::swap(sites[i], sites[GrassPatch::scatter(seed + i) % (i + 1)]);
            }

            std::vector<vec3> occupied;
            const auto plant = [&](Grove::Species& species, bool tree)
            {
                species.planted = 0;
                if (!species.limit)
                    return;
                for (auto id : sites)
                {
                    if (species.planted == species.limit)
                        break;
                    const vec2 p = vec2(1 + id % side, 1 + id / side) * (4.f / HeightField::scale) - HeightField::extent;
                    const auto key = seed + id + (tree ? 1721u : 3911u);
                    // Thin candidates before the sparse height lookup. Otherwise a
                    // small fertile strip can still fill the entire page quota.
                    if (useBiomes && Grove::random01(key + 8537u) >=
                        float(species.limit) * (tree ? 2.8f : 1.9f) / float(sites.size()))
                        continue;

                    const vec3 ground = distant ? forestGround(cell, p) : vec3(field->sample(p));
                    const float slope = ground.y * ground.y + ground.z * ground.z;
                    if (slope > (tree ? .49f : .81f))
                        continue;
                    float chance = planting(p);
                    float size = tree ? .55f + .56f * Grove::random01(key + 1103) :
                                        .19f + .25f * Grove::random01(key + 1103);
                    if (useBiomes)
                    {
                        const auto w = biome(origin + p, ground.x, slope);
                        chance *= tree ? w.z : .12f * w.x + .58f * w.y + .90f * w.z;
                        size *= .78f + .27f * w.z + .16f * w.y;
                        if (shading.water.y > 0.f)
                        {
                            const float bank = (ground.x - shading.water.x) / shading.water.y;
                            chance *= tree ? smoothstep(.45f, 1.15f, bank) : smoothstep(.14f, .8f, bank);
                        }
                    }
                    if (chance <= Grove::random01(key))
                        continue;
                    const float radius = size * (tree ? .215f : .32f);
                    if (std::ranges::any_of(occupied, [&](vec3 q)
                        {
                            const auto delta = p - vec2(q);
                            return dot(delta, delta) < (radius + q.z) * (radius + q.z);
                        }))
                        continue;
                    occupied.emplace_back(p, radius);
                    const auto root = translate(mat4(1), vec3(p.x, ground.x, p.y));
                    const float angle = 6.283185f * Grove::random01(key + 2323);
                    const float heightScale = .84f + .32f * Grove::random01(key + 3371);
                    const auto model = scale(rotate(root, angle, vec3(0, 1, 0)), vec3(size, size * heightScale, size));
                    place(species, tree, model);
                    ++species.planted;
                }
            };
            plant(grove->trees, true);
            if (!distant)
                plant(grove->bushes, false);
        }

        void plantGrove(Assets::Gltf::Scene& scene, size_t parent)
        {
            const auto prepare = [&](Grove::Species& species, bool tree)
            {
                if (!species.limit)
                    return;
                species.mesh = uint32_t(scene.meshes.size());
                species.material = uint32_t(scene.materials.size());
                scene.meshes.push_back(Grove::makeMesh(species, tree));
                auto& material = scene.materials.emplace_back();
                material.metallic = 0.f;
                material.roughness = .88f;
                material.cutoff = .39f;
            };
            prepare(grove->trees, true);
            prepare(grove->bushes, false);
            const auto add = [&](const Grove::Species& species, bool tree, const mat4& model)
            {
                scene.instances.push_back({scene.nodes.size(), species.mesh, species.material});
                scene.nodes.push_back({tree ? "Fir" : "Bush", parent, model, model});
            };
            if (!streaming)
                return scatterGrove({}, add);

            // Fixed graph slots let a recycled page change density without
            // rebuilding the global scene graph or the material table.
            for (size_t i = 0; i < pageNodes.size(); ++i)
            {
                parent = pageNodes[i];
                plantNodes[i] = scene.nodes.size();
                for (uint32_t j = 0; j < grove->trees.limit; ++j)
                    add(grove->trees, true, mat4(1));
                for (uint32_t j = 0; j < grove->bushes.limit; ++j)
                    add(grove->bushes, false, mat4(1));
            }
        }

        template<class Emit> void split(const Geometry::MeshData& ground, Emit emit)
        {
            // Normals and UVs have already been computed on the continuous grid.
            // Copy complete border vertices and keep every chunk on the same transform.
            constexpr auto side = HeightField::chunkSide, pitch = HeightField::cells + 1;
            field->planes.resize(HeightField::finePlanes * 5 / 2);
            chunks.clear();
            chunks.reserve(HeightField::chunkCount);
            for (uint32_t z = 0; z < HeightField::cells; z += side)
                for (uint32_t x = 0; x < HeightField::cells; x += side)
                {
                    Geometry::MeshData part;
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
                    emit(std::move(part), lods);
                }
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
            pageNodes[0] = surface;
            split(ground, [&](Geometry::MeshData part, const HeightField::Chunk&)
            {
                scene.instances.push_back({surface, scene.meshes.size(), material});
                scene.meshes.push_back(std::move(part));
            });
            auto& soil = scene.materials.emplace_back();
            soil.metallic = 0.f;
            soil.baseColor.repeat = soil.normal.repeat = horizon;
            scene.nodes.push_back({"Terrain", std::nullopt, mat4(1), mat4(1)});
            const size_t count = streaming ? pageNodes.size() : 1;
            for (size_t page = 1; page < count; ++page)
            {
                pageNodes[page] = scene.nodes.size();
                scene.nodes.push_back({"Terrain page", std::nullopt, mat4(1), mat4(1)});
                for (size_t chunk = 0; chunk < chunks.size(); ++chunk)
                {
                    scene.instances.push_back({pageNodes[page], scene.meshes.size(), material});
                    scene.meshes.push_back(scene.meshes[mesh + chunk]);
                }
            }

            if (horizon)
            {
                horizonNode = scene.nodes.size();
                horizonMesh = uint32_t(scene.meshes.size());
                scene.instances.push_back({horizonNode, horizonMesh, material});
                scene.nodes.push_back({"Terrain horizon", std::nullopt, mat4(1), mat4(1)});
                scene.meshes.push_back(TerrainHorizon::topology());
            }

            if (forest)
            {
                // Reserve one immutable index range per distant patch. The
                // tree atlas material is assigned after the viewer bakes it.
                forestMesh = uint32_t(scene.meshes.size());
                forestNode = scene.nodes.size();
                Geometry::MeshData patch;
                for (uint32_t j = 0; j < grove->trees.limit; ++j)
                {
                    const uint32_t k = j * 4;
                    for (int i = 0; i < 4; ++i)
                        patch.vertices.push_back({{float(i % 2), float(i / 2), 0}, vec3(0, 0, 1), {}, {}});
                    patch.indices.insert(patch.indices.end(), {k, k + 1, k + 2, k + 2, k + 1, k + 3});
                }
                for (int i = 0; i < forestPatches; ++i)
                {
                    scene.instances.push_back({scene.nodes.size(), scene.meshes.size(), material});
                    scene.nodes.push_back({"Forest patch", std::nullopt, mat4(1), mat4(1)});
                    scene.meshes.push_back(patch);
                }
            }

            if (shading.water.y > 0.f)
            {
                waterMesh = uint32_t(scene.meshes.size());
                waterMaterial = scene.materials.size();
                waterNode = scene.nodes.size();
                scene.instances.push_back({waterNode, waterMesh, waterMaterial});
                scene.nodes.push_back({"Terrain water", std::nullopt, mat4(1), mat4(1)});
                scene.meshes.push_back(TerrainHorizon::waterSurface(shading.water.x));
                auto& lake = scene.materials.emplace_back();
                lake.blend = true;
                lake.metallic = 0.f;
                lake.roughness = 1.f;
            }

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
                for (size_t page = 0; page < count; ++page)
                {
                    scene.instances.push_back({scene.nodes.size(), grass->mesh, grass->material});
                    scene.nodes.push_back({"Grass", pageNodes[page], mat4(1), mat4(1)});
                }
            }
            if (grove)
                plantGrove(scene, surface);
            if (plants)
            {
                const auto leaves = scene.meshes.size();
                scene.meshes.push_back(makeFoliage());
                slots.foliage = scene.materials.size();
                scene.materials.emplace_back().metallic = 0.f;
                for (const vec2 p : {vec2(-.85f, .53f), vec2(1.19f, .27f), vec2(-.73f, -1.25f),
                                     vec2(.93f, -.91f), vec2(-1.46f, -.45f), vec2(.81f, 1.21f)})
                {
                    const float y = field->sample(p).x;
                    if (shading.water.y > 0.f && y < shading.water.x + .25f * shading.water.y)
                        continue;
                    const auto root = translate(mat4(1), vec3(p.x, y - .015f, p.y));
                    const auto model = scale(rotate(root, p.x * 5.f, vec3(0, 1, 0)), vec3(.48f + .17f * p.y));
                    scene.instances.push_back({scene.nodes.size(), leaves, *slots.foliage});
                    scene.nodes.push_back({"Foliage", streaming ? std::nullopt : std::optional(surface), model, model});
                }
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
