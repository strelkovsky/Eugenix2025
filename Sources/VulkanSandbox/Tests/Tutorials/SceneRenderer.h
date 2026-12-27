#pragma once

#include "StaticScene.h"
#include <bit>
#include "InstancedScene.h"
#include "Render/Vulkan/RenderScene.h"
#include "Engine/Render/RenderQueue.h"

namespace Eugenix::Assets::Gltf
{
    struct Scene;
}

namespace Eugenix::Vulkan::Tutorial
{
    inline vec4 materialFlags(const SceneMaterial& m)
    {
        // flags.x bit 0 is foliage, bit 1 selects normal Z reconstruction per material.
        const bool bc5 = m.normal && m.normal->format == VK_FORMAT_BC5_UNORM_BLOCK;
        // The fragment shader resolves pavement (-1) and windows (2) before packing glass into one bit.
        const float surface = m.pavement ? -1.f : m.window ? 2.f : float(m.glass);
        // The fourth slot is shared exclusively by emission (+1) or depth (-metres).
        const float detail = m.depthMap ? -m.reliefMetres : float(m.emission != nullptr);
        return vec4(float(m.foliage) + (bc5 ? 2.f : 0.f), surface, detail,
                    m.properties ? m.roughnessScale : 0.f);
    }

    // forward() records a complete standalone scene. draw() and drawShadows() also
    // work inside a graph that owns the render targets and pass lifetime.
    class SceneRenderer
    {
      public:
        enum class Casters
        {
            All,
            Static,
            Dynamic
        };

        // Shader ABI shared by the forward, G-buffer and shadow variants of Bistro.glsl.
        struct alignas(16) ReflectionProbe
        {
            vec4 center, lower, upper;
        };

        struct alignas(16) Params
        {
            mat4 vp, inverseVP, lightVP;
            vec3 eye;
            float specularAA;
            vec4 sun, settings, material, positionStep;
            vec4 probeFrame;
            std::array<ReflectionProbe, 2> probes;
            vec4 shadowFilter;
            std::array<vec4, 2> cascades;
            std::array<vec4, 12> lamps;
            vec4 localShadow;
            mat4 rainVP;
            vec4 weather, clouds, wind, shafts;
        };
        static_assert(offsetof(Params, specularAA) == 204 && sizeof(Params) == 768);

        Pass<Params> surface{{"Bistro.vert", "Bistro.frag"}};
        Pass<Params> shadow{{"BistroShadow.vert", "BistroShadow.frag"}};

        struct Sun
        {
            vec3 direction;
            mat4 viewProjection; // Vulkan depth [0, 1].
            float lodTexels{};   // Orthographic shadow map. Zero keeps all casters at LOD0.
        };

        Result<> uploadGltf(RasterLesson& app, InstancedScene& output, const Assets::Gltf::Scene& source,
                            const mat4& root = mat4(1));

        Result<> upload(RasterLesson& app, StaticScene& output, std::span<const SceneObject> objects,
                        std::vector<SceneMaterial> materials)
        {
            StaticScene scene;
            scene.materials = std::move(materials);
            Geometry::MeshData data;
            EX_TRY(scene.build(objects, data));
            uint32_t indexCount{};
            EX_TRY(app.uploadGeometry(data, Geometry::VertexFormat::Textured, scene.mesh, indexCount));
            output = std::move(scene);
            return {};
        }

        // Standalone forward path with analytic sky lighting. The probe variant needs
        // no precomputed environment, descriptor indexing or benchmark-specific data.
        Result<> forward(RasterLesson& app, const StaticScene& scene, const SceneView& view,
                         const Sun& sun, Texture* shadowMap, SceneDrawStats& stats)
        {
            shadow.program.vertex = "BistroShadow.vert";
            shadow.program.fragment = "BistroShadow.frag";
            surface.program.vertex = "Bistro.vert";
            surface.program.fragment = "BistroProbe.frag";
            return recordForward(app, scene.mesh, view, sun, shadowMap, [&](const Params& p, ScenePass pass)
            {
                return pass == ScenePass::Shadow ? drawShadows(app, scene.view(), p, p.lightVP)
                                                 : draw(app, scene.view(), view, shadowMap, stats);
            });
        }

        Result<> configureIndirect(RasterLesson& app, InstancedScene& scene)
        {
            const auto& features = app._config.vulkan.features;
            if (!features.drawIndirectFirstInstance)
                return {};

            uint32_t count{};
            vkGetPhysicalDeviceQueueFamilyProperties(app._physicalDevice, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(app._physicalDevice, &count, families.data());
            if (!(families[*app._queueFamilyIndices.graphics].queueFlags & VK_QUEUE_COMPUTE_BIT))
                return {};

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
            scene.gpu.maxStorageRange = props.limits.maxStorageBufferRange;
            scene.gpu.maxGroups = props.limits.maxComputeWorkGroupCount[0];
            scene.gpu.maxDraws = features.multiDrawIndirect ? props.limits.maxDrawIndirectCount : 1;
            scene.gpuCulling = true;
            EX_TRY(prepareBindless(app, scene, props.limits));
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(app._physicalDevice, VK_FORMAT_R32_SFLOAT, &format);
            constexpr auto required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
            scene.gpu.depthPyramid = (format.optimalTilingFeatures & required) == required;
            return {};
        }

        Result<> forward(RasterLesson& app, InstancedScene& scene, const SceneView& view,
                         const Sun& sun, Texture* shadowMap, SceneDrawStats& stats)
        {
            stats = {};
            EX_TRY(scene.update());
            prepareCulling(app, scene, view, sun, shadowMap->extent);

            EX_TRY(prepareShadows(app, scene, sun, shadowMap));
            auto* lightingMap = scene.stats.split ? scene.compositeShadow : shadowMap;

            const auto capacity = scene.stats.indirect ? scene.streamTail() + scene.gpu.transparent.size()
                                                       : 2 * scene.objects.size();
            const auto bytes = capacity * sizeof(InstancedScene::Transform);
            if (!bytes)
                return fail(ErrorKind::InvalidState, "No scene instances");
            if (!scene.stream || scene.stream->size() < bytes)
            {
                VkPhysicalDeviceProperties props{};
                vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
                if (bytes > props.limits.maxStorageBufferRange)
                    return fail(ErrorKind::Unsupported, "Instance stream exceeds maxStorageBufferRange");
                EX_ASSIGN(scene.stream, app.frameStorage(bytes));
                scene.ordered.reserve(2 * scene.objects.size());
            }

            if (scene.stats.indirect)
                EX_TRY(cullInstances(app, scene, view, sun));
            stats.triangles = stats.visibleTriangles = scene.stats.triangles;
            stats.levels = scene.stats.levels;
            shadow.program.vertex = "BistroGltfShadow.vert";
            shadow.program.fragment = "BistroGltfShadow.frag";
            surface.program.vertex = "BistroGltf.vert";
            surface.program.fragment = "BistroGltf.frag";
            EX_TRY(recordForward(app, scene.mesh, view, sun, shadowMap, [&](const Params& p, ScenePass pass)
            {
                if (isShadow(pass))
                    shadow.params = p;
                return drawInstances(app, scene, view, lightingMap, stats, pass);
            }, &scene));

            // CPU-sorted transparent objects occupy the disjoint tail after the GPU lists.
            if (!scene.ordered.empty())
            {
                const auto offset = scene.stats.indirect ? scene.streamTail() : 0;
                const auto stride = sizeof(InstancedScene::Transform);
                EX_TRY(scene.stream->write(scene.ordered.data(), scene.ordered.size() * stride, offset * stride));
            }
            if (scene.cacheShadows)
                scene.cachedShadow = shadowKey(scene, sun, shadowMap);
            scene.dynamicDirty = false;
            return {};
        }

        static Result<> bindMaterial(RasterLesson& app, Pass<Params>& pass, const SceneMaterial& m,
                                     Texture* shadowMap)
        {
            auto& bindings = app.bindings;
            pass.params.material = materialFlags(m);
            // Binding 10 belongs to the lighting pass and survives material switches.
            bindings.materialMask = 0xf; // Only the four material maps, never depth or lighting LUTs.
            bindings.textures[0] = m.albedo;
            bindings.textures[1] = m.normal;
            bindings.textures[2] = m.properties ? m.properties : m.normal;
            bindings.textures[3] = m.depthMap ? m.depthMap : m.emission ? m.emission : m.albedo;
            bindings.textures[4] = shadowMap;
            return app.bindDraw();
        }

        Result<> draw(RasterLesson& app, const RenderScene& scene, const SceneView& view,
                      Texture* shadowMap, SceneDrawStats& stats)
        {
            app.use(surface);
            stats = {};
            const auto parts = view.byMaterial ? scene.groups : scene.primitives;
            auto& queueStats = app._stats.queue;
            _queue.Begin(view.eye, parts.size(), Render::QueueSubmission::Direct,
                         {view.stableVP, Math::Frustum::NearNO, queueStats.frustumCulling, &app._queueDebug});
            for (uint32_t i = 0; i < parts.size(); ++i)
            {
                const auto& part = parts[i];
                scene.withFrustumBounds(part, view.sphereFrustum, [&](const auto& bounds)
                {
                    _queue.SubmitBounded(
                        {.layer = scene.materials[part.material].transparent() ? Render::RenderLayer::Transparent
                                                                               : Render::RenderLayer::Opaque,
                         .material = part.material, .mesh = i, .dataIndex = i, .batchable = false},
                        bounds, part.bounds.center);
                });
            }

            // Each primitive is tested independently. Only merge consecutive visible indices.
            const auto sameMaterial = [](const Render::RenderItem& a, const Render::RenderItem& b)
            { return a.material == b.material; };
            for (auto batch : _queue.Sorted(queueStats) | std::views::chunk_by(sameMaterial))
            {
                const auto& material = scene.materials[batch.front().material];
                EX_TRY(bindMaterial(app, surface, material, shadowMap));
                uint32_t first = 0, count = 0;
                for (const auto& item : batch)
                {
                    const auto& part = parts[item.dataIndex];
                    stats.visibleTriangles += part.count / 3;
                    // In material mode a single coarse visibility test can cover many primitives.
                    for (const auto& primitive :
                         scene.primitives.subspan(part.primitiveStart, part.primitiveCount))
                    {
                        unsigned level = 0;
                        if (view.pixelBudget > 0.f && primitive.lods.front().count)
                        {
                            level = Geometry::SelectLod(primitive.lods, view.lodDistance(primitive),
                                                        view.focalPixels, view.pixelBudget);
                        }
                        ++stats.levels[level];
                        const auto range = level ? primitive.lods[level - 1]
                                                 : Geometry::LodRange{primitive.first, primitive.count};
                        if (count && first + count != range.first)
                        {
                            app.drawIndexedBound(count, 1, first, 0);
                            ++stats.draws;
                            count = 0;
                        }
                        if (!count)
                            first = range.first;
                        count += range.count;
                        stats.triangles += range.count / 3;
                    }
                }
                app.drawIndexedBound(count, 1, first, 0);
                ++stats.draws;
            }
            return {};
        }

        Result<> drawShadows(RasterLesson& app, const RenderScene& scene, const Params& p,
                             const mat4& projection, Casters casters = Casters::All)
        {
            app.use(shadow);
            shadow.params = p;
            shadow.params.lightVP = projection;
            // Keep off-camera occluders. Only reject bounds outside the light frustum.
            const auto planes = Math::Frustum::ExtractPlanes(shadow.params.lightVP, Math::Frustum::NearZO);
            for (const auto& group : scene.groups)
            {
                if (scene.materials[group.material].transparent())
                    continue;
                const bool foliage = scene.materials[group.material].foliage;
                if (casters != Casters::All && foliage != (casters == Casters::Dynamic))
                    continue;
                if (!Math::Frustum::Visible(planes, mat4(1), scene.sweptBox(group)))
                    continue;

                bool bound = false;
                uint32_t first = 0, count = 0;
                for (const auto& part : scene.primitives.subspan(group.primitiveStart, group.primitiveCount))
                {
                    if (!Math::Frustum::Visible(planes, mat4(1), scene.sweptBox(part)))
                        continue;
                    // Bind only if the light sees at least one primitive in the group.
                    if (!bound)
                    {
                        shadow.params.material.x = float(foliage);
                        const auto& material = scene.materials[group.material];
                        app.bindings.textures[0] = material.albedo;
                        EX_TRY(app.bindDraw());
                        bound = true;
                    }
                    if (count && first + count != part.first)
                    {
                        app.drawIndexedBound(count, 1, first, 0);
                        count = 0;
                    }
                    if (!count)
                        first = part.first;
                    count += part.count;
                }
                if (count)
                    app.drawIndexedBound(count, 1, first, 0);
            }
            return {};
        }

      private:
        enum class ScenePass { Shadow, StaticShadow, Early, Camera };

        static bool isShadow(ScenePass pass)
        {
            return pass == ScenePass::Shadow || pass == ScenePass::StaticShadow;
        }

        static InstancedScene::ShadowKey shadowKey(const InstancedScene& scene, const Sun& sun, Texture* map)
        {
            const auto& stats = scene.stats;
            return {map->handle(), sun.viewProjection, scene.objects.size(), stats.shadowLimit,
                    stats.indirect, stats.bindless, stats.split};
        }

        static Result<> prepareShadows(RasterLesson& app, InstancedScene& scene, const Sun& sun, Texture* map)
        {
            auto& stats = scene.stats;
            if (stats.split && (map->format != VK_FORMAT_D32_SFLOAT || map->samples != VK_SAMPLE_COUNT_1_BIT ||
                                map->layers != 1 || map->levels != 1))
            {
                stats.split = false;
                if (scene.dynamicDirty)
                    scene.invalidateShadowMap();
            }

            // In split mode the original map contains only static depth. Never copy last frame's
            // combined depth back into it, even when a moving object stops or becomes invisible.
            const auto layout = stats.split ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                            : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            const bool hit = scene.cacheShadows && scene.cachedShadow == shadowKey(scene, sun, map) &&
                             map->layout == layout;
            if (!hit)
                scene.invalidateShadowMap();
            stats.shadowReused = hit;
            if (!stats.split)
                return {};

            auto*& combined = scene.compositeShadow;
            if (!combined || combined->extent.width != map->extent.width || combined->extent.height != map->extent.height)
            {
                combined = &app.images.emplace_back();
                EX_TRY(combined->init(app._device, app._deviceMemoryProperties, map->extent, map->format, 1,
                                      VK_SAMPLE_COUNT_1_BIT, 1, app.imageBarriers, VK_IMAGE_USAGE_TRANSFER_DST_BIT));
            }
            stats.staticReused = hit;
            stats.shadowReused = hit && !scene.dynamicDirty && combined->layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            return {};
        }

        static void restoreStaticDepth(RasterLesson& app, Texture* source, Texture* target)
        {
            if (source->layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
                source->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            target->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkImageCopy copy{};
            copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
            copy.extent = {source->extent.width, source->extent.height, 1};
            ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyRead, .image = source->handle()});
            ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyWrite, .image = target->handle()});
            vkCmdCopyImage(app.cmd, source->handle(), source->layout, target->handle(), target->layout, 1, &copy);
        }

        Result<> recordForward(RasterLesson& app, const Mesh& mesh, const SceneView& view,
                               const Sun& sun, Texture* shadowMap, auto record, InstancedScene* instances = nullptr)
        {
            Params p{};
            p.vp = view.stableVP;
            p.eye = view.eye;
            p.sun = vec4(sun.direction, 0);
            p.lightVP = sun.viewProjection;
            p.shadowFilter.w = 1.f;
            p.positionStep = vec4(1, 1, 1, -1);
            p.specularAA = 1.f;

            app.select(mesh);
            const bool split = instances && instances->stats.split;
            auto* lightingMap = split ? instances->compositeShadow : shadowMap;
            if (!instances || !instances->stats.shadowReused)
            {
                const auto depthPass = [&](Texture* target, ScenePass pass, bool load)
                {
                    app.bindings = {};
                    app.begin({}, target, load);
                    auto result = record(p, pass);
                    app.end();
                    return result;
                };
                if (split)
                {
                    if (instances->stats.buildStatic())
                        EX_TRY(depthPass(shadowMap, ScenePass::StaticShadow, false));
                    restoreStaticDepth(app, shadowMap, lightingMap);
                }
                EX_TRY(depthPass(lightingMap, ScenePass::Shadow, split));
                app.sample(lightingMap);
            }

            app.bindings = {.cube = lightingMap};
            surface.program.blend = Blend::Opaque;
            surface.program.depthWrite = true;
            surface.params = p;
            if (instances && instances->stats.temporal)
            {
                auto* depth = instances->occlusion.depth;
                app.begin({app.color}, depth);
                auto early = record(p, ScenePass::Early);
                app.end();
                if (!early)
                    return early;

                EX_TRY(cullLate(app, *instances));
                app.barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                app.begin({app.color}, depth, true);
            }
            else
                app.start();
            auto rendered = record(p, ScenePass::Camera);
            app.end();
            return rendered;
        }

        Pass<Params> cameraDepth{{"BistroGltfDepth.vert", "BistroGltfBindlessShadow.frag"}};

#include "SceneIndirect.inl"

        Result<> bindInstanceMaterial(RasterLesson& app, const SceneMaterial& material, Texture* shadowMap,
                                      bool depthOnly)
        {
            app.push(material.factors);
            if (depthOnly)
            {
                app.bindings.textures[0] = material.albedo;
                EX_TRY(app.bindDraw());
            }
            else
            {
                surface.program.blend = material.transparent() ? Blend::Premultiplied : Blend::Opaque;
                surface.program.depthWrite = !material.transparent();
                app.bindings.textures[5] = material.occlusion;
                EX_TRY(bindMaterial(app, surface, material, shadowMap));
            }
            return {};
        }

        // Use the same queue and stream for both passes. A shadow draw can see objects outside the camera.
        Result<> drawInstances(RasterLesson& app, InstancedScene& scene, const SceneView& view,
                               Texture* shadowMap, SceneDrawStats& stats, ScenePass stage)
        {
            const bool depthOnly = isShadow(stage);
            auto& pass = depthOnly ? shadow : surface;
            app.use(pass);
            app.bindings.instances = scene.stream;
            auto& queueStats = app._stats.queue;
            queueStats.supportsInstancing = true;
            const bool indirect = scene.stats.indirect;
            if (indirect)
            {
                EX_TRY(drawIndirect(app, scene, shadowMap, stats, stage));
                if (stage != ScenePass::Camera || scene.gpu.transparent.empty())
                    return {};
            }

            const auto& objects = indirect ? scene.gpu.transparent : scene.objects;
            const auto offset = indirect ? scene.streamTail() : 0u;
            const auto frustum = depthOnly ? Render::QueueFrustum(pass.params.lightVP, Math::Frustum::NearZO, true)
                                           : Render::QueueFrustum(view.stableVP, Math::Frustum::NearNO,
                                                                  queueStats.frustumCulling, &app._queueDebug);
            _queue.Begin(view.eye, objects.size(), Render::QueueSubmission::Direct, frustum);
            for (const auto& object : objects)
            {
                const auto& node = scene.graph[object.node];
                const bool transparent = scene.materials[object.material].transparent();
                if (depthOnly && scene.stats.split &&
                    bool(scene.dynamicNodes[object.node]) != (stage == ScenePass::Shadow))
                    continue;
                if (!node.worldVisible || (depthOnly && transparent))
                    continue;

                const auto& bounds = scene.ranges[object.mesh].bounds;
                const auto center = vec3(node.world * vec4(bounds.center, 1));
                _queue.SubmitBounded({.layer = transparent ? Render::RenderLayer::Transparent
                                                           : Render::RenderLayer::Opaque,
                                      .material = object.material, .mesh = object.mesh, .model = node.world,
                                      .dataIndex = uint32_t(object.node)}, bounds, center);
            }

            // Keep RenderStats and queue debugging scoped to camera visibility as in the static path.
            for (const auto batch : _queue.Batches(Render::TransparentOrder::BackToFront,
                                                   depthOnly ? nullptr : &queueStats))
            {
                const auto& first = batch.front();
                const auto& range = scene.ranges[first.mesh];
                const auto& material = scene.materials[first.material];
                const auto start = uint32_t(scene.ordered.size());
                for (const auto& item : batch)
                    scene.ordered.push_back(scene.transforms[item.dataIndex]);
                const auto count = uint32_t(scene.ordered.size()) - start;

                EX_TRY(bindInstanceMaterial(app, material, shadowMap, depthOnly));

                const auto step = queueStats.autoInstance ? count : 1u;
                for (uint32_t i = 0; i < count; i += step)
                    app.drawIndexedBound(range.count, step, range.first, 0, offset + start + i);

                if (depthOnly)
                {
                    scene.stats.shadowCasters += count;
                    scene.stats.shadowLevels[0] += count;
                    scene.stats.shadowTriangles += count * (range.count / 3);
                    scene.stats.shadowDraws += count / step;
                }
                else
                {
                    scene.stats.visible += count;
                    stats.levels[0] += count;
                    stats.draws += count / step;
                    stats.triangles += count * (range.count / 3);
                    stats.visibleTriangles = stats.triangles;
                    if (step > 1)
                    {
                        ++queueStats.instancedDraws;
                        queueStats.instancedItems += count;
                    }
                }
            }
            return {};
        }

        Render::RenderQueue _queue;
    };
} // namespace Eugenix::Vulkan::Tutorial
