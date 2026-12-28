#pragma once

#include "GltfScene.h"
#include "Engine/Imaging/NormalMap.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Recessed grout and bevels share one profile across all maps.
    inline SceneRenderer::Relief tiledFloor(size_t material)
    {
        constexpr int size = 512;
        const auto edge = [](float u, float v)
        {
            const vec2 p = abs(fract(vec2(u, v) * vec2(12, 9)) - .5f);
            return .5f - std::max(p.x, p.y);
        };
        const auto profile = [&](float u, float v)
        {
            const float d = edge(u, v);
            return .8f * smoothstep(.024f, .059f, d) + .2f * smoothstep(.059f, .105f, d);
        };

        SceneRenderer::Relief relief{material};
        relief.normal = Imaging::CreateNormalMap<size>(
            [&](float u, float v) { return .009f * profile(u, v); },
            [](float, float) -> uint8_t { return 255; });
        relief.albedo = Imaging::GenerateRgba8<size>([&](int x, int y)
        {
            const auto u = (x + .5f) / size, v = (y + .5f) / size;
            const float grain = .04f * std::sin(90.f * u + 6.f * std::sin(28.f * v));
            const float tile = ((int(u * 12) + int(v * 9)) & 1) ? .72f : .91f;
            const float d = edge(u, v);
            const auto color = d > .115f && d < .14f ? vec3(1.f, .68f, .34f) : vec3(tile + grain);
            return Imaging::Opaque(mix(vec3(.24f), color, smoothstep(.024f, .045f, d)));
        });
        relief.properties = Imaging::GenerateRgba8<size>([&](int x, int y)
        {
            const float h = profile((x + .5f) / size, (y + .5f) / size);
            return Imaging::Rgba8{255, Imaging::Unorm8(1.f - .58f * h), Imaging::Unorm8(h), Imaging::Unorm8(1.f - h)};
        });
        return relief;
    }

    // Authored in sRGB. The rib and fine veins follow the blade's own UVs.
    inline Imaging::ImageData leafAlbedo()
    {
        constexpr int size = 256;
        return Imaging::GenerateRgba8<size>([](int x, int y)
        {
            const float u = (x + .5f) / size, v = (y + .5f) / size;
            const float edge = std::abs(2.f * u - 1.f);
            const float veins = std::sin(130.f * v - 21.f * edge + 2.f * std::sin(14.f * v));
            const float grain = std::sin(443.f * u + 2.f * veins);
            const float rib = 1.f - smoothstep(.01f, .065f - .04f * v, edge);
            const float rim = smoothstep(.88f, 1.f, edge);
            auto color = mix(vec3(.085f, .19f, .11f), vec3(.32f, .58f, .23f), v);
            color *= 1.f + .055f * grain + .09f * veins;
            color += vec3(.24f, .18f, .07f) * (rib + .6f * rim);
            // The opaque demo material can use alpha for optical thickness.
            // The central vein and base absorb more light than the thin edges.
            auto rgba = Imaging::Opaque(color);
            rgba[3] = Imaging::Unorm8(.17f + .3f * (1.f - v) + .58f * rib + .04f * veins - .09f * rim);
            return rgba;
        });
    }

    // Radial rosette. Each blade has a raised midrib, an arch and a narrow tip.
    // The local base stays at y = 0 for every instance and every generated LOD.
    inline Geometry::MeshData makeFoliage()
    {
        Geometry::MeshData mesh;
        constexpr int segments = 12;
        for (int leaf = 0; leaf < 54; ++leaf)
        {
            const float angle = 2.399963f * leaf;
            const float age = (leaf + .5f) / 54.f;
            const float length = .74f + .18f * std::sin(7.f * angle);
            const float reach = .055f + .29f * age;
            const vec3 radial(std::cos(angle), 0.f, std::sin(angle));
            const vec3 side(-radial.z, 0.f, radial.x);
            const vec3 up(0, 1, 0);
            for (int j = 0; j <= segments; ++j)
            {
                const float t = float(j) / segments;
                const float arch = .82f * age;
                const auto center = radial * (.055f * age + reach * t * t) + up * (length * t * (1.f - arch * t));
                const auto tangent = normalize(radial * (2.f * reach * t) + up * (length * (1.f - 2.f * arch * t)));
                const auto normal = normalize(cross(side, tangent));
                const float width = .003f + (.026f + .019f * age) * std::sin(3.14159265f * t);
                const auto first = uint32_t(mesh.vertices.size());
                for (int k = -1; k <= 1; ++k)
                {
                    const auto p = center + width * (side * float(k) + normal * (k == 0 ? .24f : 0.f));
                    mesh.vertices.push_back({p, normalize(normal + side * (.45f * k)), {.5f * (k + 1), t}, {}});
                }
                if (j)
                    for (auto i : {first - 3, first - 2})
                        mesh.indices.insert(mesh.indices.end(), {i, i + 1, i + 3, i + 3, i + 1, i + 4});
            }
        }
        return mesh;
    }

    // A small open-front gallery in normalized world units. The same imported
    // model, materials and scene graph are used in all three reflection modes.
    struct RoomMaterials
    {
        size_t floor{};
        int amber{}, blue{};
        std::optional<size_t> foliage;
    };

    inline Result<RoomMaterials> addProbeRoom(Assets::Gltf::Scene& scene, const mat4& fit, float halfHeight,
                                             bool tiled, bool openRoof = false, bool plants = false,
                                             GrassPatch* grass = nullptr)
    {
        auto box = Geometry::CreateBox();
        if (!box)
            return fail(ErrorKind::Asset, "Could not create probe room");
        const auto mesh = scene.meshes.size();
        scene.meshes.push_back(std::move(*box));

        const mat4 subject = scale(mat4(1), vec3(.55f)) * fit;
        for (auto& node : scene.nodes)
            node.parent = node.parent ? *node.parent + 1 : 0;
        scene.nodes.insert(scene.nodes.begin(), {"Subject", std::nullopt, subject, subject});
        for (auto& item : scene.instances)
            ++item.node;

        const auto material = [&](vec3 color, vec3 light = vec3(0), float metal = 0.f, float rough = .7f)
        {
            auto& m = scene.materials.emplace_back();
            m.color = vec4(color, 1);
            m.emissive = light;
            m.metallic = metal;
            m.roughness = rough;
            return scene.materials.size() - 1;
        };
        const auto block = [&](const char* name, vec3 center, vec3 size, size_t index)
        {
            const auto transform = scale(translate(mat4(1), center), size);
            scene.instances.push_back({scene.nodes.size(), mesh, index});
            scene.nodes.push_back({name, std::nullopt, transform, transform});
        };

        const auto graphite = material({.065f, .08f, .11f}, vec3(0), .4f, .38f);
        const auto floor = material({.18f, .2f, .24f}, vec3(0), .55f, .26f);
        if (tiled)
        {
            scene.materials[floor].color = vec4(.31f, .36f, .43f, 1.f);
            scene.materials[floor].roughness = .78f;
        }
        const auto warm = material({.6f, .13f, .045f});
        const auto cool = material({.04f, .19f, .38f});
        const auto amber = material(vec3(.25f), {6.f, 1.55f, .24f});
        const auto blue = material(vec3(.25f), {.25f, 2.7f, 6.f});
        if (tiled)
        {
            // A single horizontal surface keeps the tiles off thin box edges.
            auto plane = Geometry::CreatePlane(3.04f, 2.3f);
            if (!plane)
                return fail(ErrorKind::Asset, "Could not create the tiled floor");
            const auto transform = translate(mat4(1), vec3(0, -.96f, 0));
            scene.instances.push_back({scene.nodes.size(), scene.meshes.size(), floor});
            scene.nodes.push_back({"Floor", std::nullopt, transform, transform});
            scene.meshes.push_back(std::move(*plane));
        }
        else
            block("Floor", {0, -.99f, 0}, {3.04f, .06f, 2.3f}, floor);
        if (!openRoof)
            block("Ceiling", {0, 1.03f, 0}, {3.04f, .06f, 2.3f}, graphite);
        block("Back", {0, .02f, -1.08f}, {3.04f, 2, .06f}, graphite);
        const float top = -std::min(.86f, .55f * halfHeight);
        block("Plinth", {0, (top - 1.02f) * .5f, 0}, {1.14f, top + .90f, 1.06f}, graphite);
        block("Plinth cap", {0, top - .03f, 0}, {1.24f, .06f, 1.16f}, tiled ? graphite : floor);
        for (float side : {-1.f, 1.f})
        {
            const auto light = side < 0 ? amber : blue;
            block("Wall", {side * 1.53f, .02f, 0}, {.06f, 2, 2.3f}, side < 0 ? warm : cool);
            for (int i = 0; i < 5; ++i)
                block("Baffle", {side * (.85f + i * .048f), .02f, -1.02f}, {.024f, 1.96f, .09f}, graphite);
            block("Floor strip", {side * 1.13f, -.958f, .03f}, {.035f, .01f, 2.16f}, light);
            block("Back strip", {side * 1.13f, .02f, -1.035f}, {.035f, 1.96f, .02f}, light);
            block("Softbox", {side * 1.48f, .12f, .48f}, {.035f, 1.48f, .40f}, light);
            block("Ceiling strip", {side * .89f, .98f, 0}, {.11f, .025f, 2.12f}, light);
            block("Plinth strip", {side * .31f, top - .045f, .583f}, {.61f, .012f, .01f}, light);
        }
        std::optional<size_t> foliage;
        if (plants)
        {
            const auto leaves = scene.meshes.size();
            scene.meshes.push_back(makeFoliage());
            foliage = material(vec3(1.f), vec3(0), 0.f, .48f);
            const auto soil = material({.029f, .016f, .01f}, vec3(0), 0.f, .95f);
            scene.materials[*foliage].doubleSided = true;
            for (float side : {-1.f, 1.f})
                for (int i = 0; i < 2; ++i)
                {
                    const float x = side * (i ? .89f : .91f);
                    const float z = i ? -.48f : .71f;
                    const float height = i ? .49f : .25f;
                    block("Planter", {x, -.96f + height * .5f, z}, {.38f, height, .38f}, graphite);
                    const float topY = -.96f + height;
                    block("Soil", {x, topY + .005f, z}, {.34f, .01f, .34f}, soil);
                    for (float sign : {-1.f, 1.f})
                    {
                        block("Rim", {x + sign * .18f, topY + .017f, z}, {.02f, .034f, .38f}, graphite);
                        block("Rim", {x, topY + .017f, z + sign * .18f}, {.34f, .034f, .02f}, graphite);
                    }
                    const auto root = translate(mat4(1), vec3(x, topY, z));
                    const auto m = scale(rotate(root, side + 1.7f * i, vec3(0, 1, 0)), vec3(i ? 1.25f : .92f));
                    scene.instances.push_back({scene.nodes.size(), leaves, *foliage});
                    scene.nodes.push_back({"Foliage", std::nullopt, m, m});
                }
        }
        if (grass)
        {
            grass->width = plants ? 1.28f : 2.76f;
            grass->columns = (plants ? 3 : 5) * grass->rows;
            grass->mesh = uint32_t(scene.meshes.size());
            grass->material = uint32_t(material(vec3(1.f), vec3(0), 0.f, .72f));
            scene.meshes.push_back(GrassPatch::tuft());
            const auto soil = material({.033f, .022f, .009f}, vec3(0), 0.f, .95f);
            block("Turf", {0, -.952f, .864f}, {grass->width + .02f, .016f, grass->depth + .02f}, soil);
            const auto root = translate(mat4(1), vec3(0, -.945f, .864f));
            scene.instances.push_back({scene.nodes.size(), grass->mesh, grass->material});
            scene.nodes.push_back({"Grass", std::nullopt, root, root});
        }
        return RoomMaterials{floor, int(amber), int(blue), foliage};
    }
} // namespace Eugenix::Vulkan::Tutorial
