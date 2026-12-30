#pragma once

#include "SceneRenderer.h"
#include "TerrainMorph.h"
#include "GroveImpostor.h"
#include "Engine/Assets/StaticGltf.h"

namespace Eugenix::Vulkan::Tutorial
{
    inline Result<SceneRenderer::Relief> loadRelief(const Assets::Gltf::Scene& scene, size_t index,
                                                     const std::filesystem::path& path)
    {
        if (index >= scene.materials.size())
            return fail(ErrorKind::Asset, "Invalid glTF POM material index");
        auto depth = Assets::LoadImage(path, Assets::ImageChannels::RGBA);
        if (!depth)
            return fail(ErrorKind::Asset, depth.error());

        // Preserve the original image for other materials and shared ORM maps.
        // Never rescale the roughness or metallic channels to fit a sidecar.
        const auto image = scene.materials[index].metallicRoughness.image;
        const auto* source = image ? &scene.images[*image] : nullptr;
        if (source && (source->width != depth->width || source->height != depth->height || source->channels != 4))
            return fail(ErrorKind::Asset, "POM depth must match the metallic/roughness texture size");

        SceneRenderer::Relief relief{index};
        auto& packed = relief.properties;
        packed = {depth->width, depth->height, 4};
        packed.pixels.resize(depth->size(), 255);
        if (source)
            std::copy_n(source->pixels.get(), source->size(), packed.pixels.begin());
        for (size_t i = 0; i < packed.pixels.size(); i += 4)
            packed.pixels[i + 3] = depth->pixels[i];
        return relief;
    }

    // One upload per (image, encoding, addressing mode). The same image
    // can provide both linear metallic/roughness and occlusion data.
    inline Status SceneRenderer::uploadGltf(RasterLesson& app, InstancedScene& output,
                                             const Assets::Gltf::Scene& source, const mat4& root,
                                             const Relief* relief, const GrassPatch* grass,
                                             const Ground* ground)
    {
        if (relief && relief->material >= source.materials.size())
            return fail(ErrorKind::Asset, "Invalid glTF relief override");

        enum class Encoding { Linear, SRGB, Normal };
        using Key = std::tuple<size_t, Encoding, bool>;
        std::map<Key, Texture*> cache;
        const auto texture = [&](const Assets::Gltf::Map& map, Encoding encoding,
                                 const Imaging::ImageData* replacement = nullptr) -> Result<Texture*>
        {
            const auto id = map.image.value_or(source.images.size());
            if (!replacement && !map.image && encoding == Encoding::Normal)
                encoding = Encoding::Linear; // Share the white fallback.
            const Key key{id, encoding, map.repeat};
            const auto found = cache.find(key);
            if (!replacement && found != cache.end())
                return found->second;

            Texture* result{};
            const auto format = encoding == Encoding::SRGB ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
            if (replacement || map.image)
            {
                const auto* image = replacement ? nullptr : &source.images[id];
                const auto* pixels = replacement ? replacement->pixels.data() : image->pixels.get();
                const auto width = replacement ? replacement->width : image->width;
                const auto height = replacement ? replacement->height : image->height;
                const auto bytes = replacement ? replacement->pixels.size() : image->size();
                if (replacement && (!replacement->Valid() || replacement->channels != 4 || replacement->layers != 1))
                    return fail(ErrorKind::Asset, "Invalid glTF replacement texture");
                std::vector<uint8_t> normal;
                if (encoding == Encoding::Normal)
                {
                    // glTF ignores normal alpha. Store |N.xy|² so the ordinary
                    // linear mip chain preserves its mean as well as mean N.xy.
                    if (image && image->channels != 4)
                        return fail(ErrorKind::Asset, "Expected RGBA glTF normals");
                    normal.assign(pixels, pixels + bytes);
                    for (size_t i = 0; i < normal.size(); i += 4)
                    {
                        const int x = 2 * normal[i] - 255;
                        const int y = 2 * normal[i + 1] - 255;
                        normal[i + 3] = uint8_t(std::min(255, (x * x + y * y + 127) / 255));
                    }
                    pixels = normal.data();
                }
                EX_ASSIGN(result, app.pixels(width, height, format, pixels, bytes, true));
            }
            else
            {
                // Missing maps contribute the multiplicative identity. Normals are bypassed in GLSL.
                constexpr uint32_t white = 0xffffffffu;
                EX_ASSIGN(result, app.pixels(1, 1, format, &white, sizeof(white), false));
            }
            result->repeat = map.repeat;
            if (!replacement)
                cache.emplace(key, result);
            return result;
        };

        std::vector<SceneMaterial> materials;
        for (const auto& m : source.materials)
        {
            const auto* detail = relief && materials.size() == relief->material ? relief : nullptr;
            const auto* normal = detail && !detail->normal.pixels.empty() ? &detail->normal : nullptr;
            const auto* color = detail && !detail->albedo.pixels.empty() ? &detail->albedo : nullptr;
            const bool terrain = ground && materials.size() == ground->material;
            if (terrain)
            {
                color = &ground->albedo;
                normal = &ground->normal;
            }
            auto& target = materials.emplace_back();
            EX_ASSIGN(target.albedo, texture(m.baseColor, Encoding::SRGB, color));
            EX_ASSIGN(target.normal, texture(m.normal, Encoding::Normal, normal));
            auto properties = m.metallicRoughness;
            if (detail && !properties.image)
                properties.repeat = m.baseColor.repeat;
            if (terrain)
            {
                // Three linear, repeating layers occupy otherwise unused glTF slots.
                // Base colour and normals stay clamped for the original baked mode.
                EX_ASSIGN(target.properties, texture(properties, Encoding::Linear, &ground->turf));
                EX_ASSIGN(target.emission, texture(m.emission, Encoding::Linear, &ground->soil));
                EX_ASSIGN(target.occlusion, texture(m.occlusion, Encoding::Linear, &ground->rock));
            }
            else
            {
                EX_ASSIGN(target.properties, texture(properties, Encoding::Linear, detail ? &detail->properties : nullptr));
                EX_ASSIGN(target.emission, texture(m.emission, Encoding::SRGB));
                EX_ASSIGN(target.occlusion, texture(m.occlusion, Encoding::Linear));
            }
            target.doubleSided = m.doubleSided;
            target.factors.baseColor = m.color;
            target.factors.emissionCutoff = vec4(m.emissive, m.cutoff);
            target.factors.surface = {m.roughness, m.metallic, m.normalScale, m.occlusionStrength};
            target.factors.flags = {uint32_t(m.doubleSided), (normal || m.normal.image ? MaterialFactors::NormalMap : 0u) |
                                    (detail ? MaterialFactors::Relief : 0u),
                                    uint32_t(m.blend), uint32_t(materials.size() - 1)};
            if (terrain)
                target.factors.flags.y |= MaterialFactors::Terrain | (ground->splat ? MaterialFactors::Splat : 0u) |
                                          (ground->pageCount > 1 ? MaterialFactors::Streaming : 0u);
        }

        InstancedScene scene;
        // The glTF colour variants statically reference both slots. Share the
        // linear white fallback on scenes without terrain or painted weights.
        Assets::Gltf::Map control;
        control.repeat = ground && ground->horizonMesh != UINT32_MAX;
        EX_ASSIGN(scene.groundMaps[0], texture(control, Encoding::Linear, ground ? ground->splat : nullptr));
        control.repeat = true;
        EX_ASSIGN(scene.groundMaps[1], texture(control, Encoding::Linear, ground ? ground->detail : nullptr));
        if (grass)
            scene.grass = *grass;
        if (ground)
        {
            if (ground->chunks.size() != HeightField::chunkCount ||
                size_t(ground->mesh) + ground->chunks.size() * ground->pageCount > source.meshes.size())
                return fail(ErrorKind::Asset, "Invalid terrain chunk range");
            scene.groundMesh = ground->mesh;
            if (ground->pageCount > 1)
                scene.pages.resize(ground->pageCount);
            if (const auto* grove = ground->grove)
                scene.groveMaterials = {grove->trees.material, grove->bushes.material};
        }
        scene.materials = std::move(materials);
        if (!scene.graph.add("Scene", std::nullopt, root))
            return fail(ErrorKind::Asset, "Could not create glTF root");
        for (const auto& node : source.nodes)
        {
            const size_t parent = node.parent ? *node.parent + 1 : 0;
            if (!scene.graph.add(node.name, parent, node.local))
                return fail(ErrorKind::Asset, "Invalid glTF parent");
        }

        // Pack each mesh exactly once. Its vertex positions, normals and bounds stay in local space.
        Geometry::MeshData data;
        std::optional<TerrainMorph> morph;
        for (const auto& mesh : source.meshes)
        {
            if (mesh.indices.empty() || mesh.indices.size() % 3 ||
                mesh.vertices.size() > UINT32_MAX - data.vertices.size() ||
                mesh.indices.size() > UINT32_MAX - data.indices.size())
                return fail(ErrorKind::Asset, "Invalid glTF geometry size");
            const auto bounds = mesh.Bounds();
            if (!bounds)
                return fail(ErrorKind::Asset, "Invalid glTF mesh bounds");

            const auto base = uint32_t(data.vertices.size());
            if (!scene.pages.empty() && scene.ranges.size() == scene.groundMesh)
                scene.firstPageVertex = base;
            scene.ranges.push_back({uint32_t(data.indices.size()), uint32_t(mesh.indices.size()), bounds->box});
            for (const auto& vertex : mesh.vertices)
            {
                const auto n2 = dot(vertex.normal, vertex.normal);
                if (!std::isfinite(n2) || n2 <= 0.f)
                    return fail(ErrorKind::Asset, "Invalid glTF vertex normal");
            }
            data.vertices.insert(data.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
            for (auto index : mesh.indices)
            {
                if (index >= mesh.vertices.size())
                    return fail(ErrorKind::Asset, "Invalid glTF index");
                data.indices.push_back(base + index);
            }

            // All levels share the original vertices. Preserve LOD0 for shadows, transparency and CPU draws.
            auto& lods = scene.ranges.back().lods;
            const auto id = uint32_t(scene.ranges.size() - 1);
            const auto* grove = ground ? ground->grove : nullptr;
            const auto* plant = !grove ? nullptr : id == grove->trees.mesh ? &grove->trees :
                                id == grove->bushes.mesh ? &grove->bushes : nullptr;
            // The horizon already has increasing vertex spacing and a fixed
            // full-resolution inner edge. Generic simplification breaks it.
            if (ground && (id == ground->horizonMesh || id == ground->waterMesh))
                continue;
            if (ground && id >= ground->forestMesh && id - ground->forestMesh < ground->forestCount)
            {
                scene.ranges.back().forest = true;
                continue;
            }
            if (scene.isGround(id) || plant)
            {
                const auto& chunk = plant ? plant->levels : ground->chunks[(id - ground->mesh) % HeightField::chunkCount];
                for (size_t i = 0; i < lods.size(); ++i)
                {
                    const auto& level = chunk[i];
                    if (level.indices.size() > UINT32_MAX - data.indices.size())
                        return fail(ErrorKind::Asset, "Procedural LOD index overflow");
                    lods[i] = {uint32_t(data.indices.size()), uint32_t(level.indices.size()), level.error};
                    scene.lodIndexCount += lods[i].count;
                    for (auto index : level.indices)
                        data.indices.push_back(base + index);
                }
                if (plant)
                {
                    if (grove->impostorPixels > 0.f)
                    {
                        // Only the camera uses the quad immediately after the mesh LOD2.
                        // Keep the original bounds and local pivot for culling and wind.
                        if (data.vertices.size() > UINT32_MAX - 4 || data.indices.size() > UINT32_MAX - 6)
                            return fail(ErrorKind::Asset, "Grove impostor geometry overflow");
                        const auto start = uint32_t(data.vertices.size());
                        const auto radius = GroveImpostor::radius(bounds->box);
                        for (auto uv : {vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1)})
                        {
                            const vec3 p((2.f * uv - 1.f) * radius, bounds->box.center.y);
                            data.vertices.push_back({p, vec3(0, 0, 1), uv, {}});
                        }
                        data.indices.insert(data.indices.end(), {start, start + 1, start + 2,
                                                                  start + 2, start + 1, start + 3});
                        scene.lodIndexCount += 6;
                    }
                    continue;
                }
                if (!morph)
                    morph.emplace(mesh, chunk);
                const auto count = morph->append(data, mesh);
                if (!count)
                    return fail(ErrorKind::Asset, "Invalid terrain transition geometry");
                scene.ranges.back().morphIndices = count;
                if (!scene.pages.empty() && id + 1 == scene.groundMesh + HeightField::chunkCount)
                    scene.pageVertices = data.vertices.size() - scene.firstPageVertex;
                scene.lodIndexCount += count;
                continue;
            }
            if (scene.ranges.size() - 1 == scene.grass.mesh)
            {
                if (mesh.vertices.size() != GrassPatch::vertices * GrassPatch::blades ||
                    mesh.indices.size() > UINT32_MAX - data.indices.size())
                    return fail(ErrorKind::Asset, "Invalid grass geometry");
                for (uint32_t i = 0; i < 2; ++i)
                {
                    const auto first = uint32_t(data.indices.size());
                    GrassPatch::indices(data.indices, base, 2u << i);
                    const auto count = uint32_t(data.indices.size()) - first;
                    lods[i] = {first, count, i ? .014f : .0035f};
                    scene.lodIndexCount += count;
                }
                continue;
            }
            bool overflow = false;
            const auto generated = Geometry::GenerateLods(
                std::span(mesh.vertices), mesh.indices, true,
                [&](size_t i, std::span<const uint32_t> indices, float error)
                {
                    if (indices.size() > UINT32_MAX - data.indices.size())
                    {
                        overflow = true;
                        return;
                    }
                    lods[i] = {uint32_t(data.indices.size()), uint32_t(indices.size()), error};
                    scene.lodIndexCount += uint32_t(indices.size());
                    for (auto index : indices)
                        data.indices.push_back(base + index);
                },
                Geometry::LodErrorMode::Clamped, Geometry::LodGeneration::Progressive);
            if (!generated)
                return fail(ErrorKind::Asset, generated.error());
            if (overflow)
                return fail(ErrorKind::Asset, "glTF LOD index buffer exceeds 32-bit addressing");
        }
        for (const auto& instance : source.instances)
        {
            if (instance.node >= source.nodes.size() || instance.mesh >= scene.ranges.size() ||
                instance.material >= scene.materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF instance");
            scene.objects.push_back({instance.node + 1, uint32_t(instance.mesh), uint32_t(instance.material)});
        }

        scene.vertexCount = uint32_t(data.vertices.size());
        EX_TRY(app.uploadGeometry(data, Geometry::VertexFormat::Textured, scene.mesh, scene.indexCount));
        output = std::move(scene);
        return {};
    }
} // namespace Eugenix::Vulkan::Tutorial
