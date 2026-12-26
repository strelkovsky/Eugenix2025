#pragma once

#include "StaticScene.h"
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
        enum class Materials
        {
            Bistro,
            Gltf
        };

        explicit SceneRenderer(Materials materials = Materials::Bistro) : _materials(materials) {}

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
        };

        Result<> uploadGltf(RasterLesson& app, StaticScene& output, const Assets::Gltf::Scene& source,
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
            Params p{};
            p.vp = view.stableVP;
            p.eye = view.eye;
            p.sun = vec4(sun.direction, 0);
            p.lightVP = sun.viewProjection;
            p.shadowFilter.w = 1.f;
            p.positionStep = vec4(1, 1, 1, -1);
            p.specularAA = 1.f;

            if (_materials == Materials::Gltf)
                shadow.program.fragment = "BistroGltfShadow.frag";
            app.select(scene.mesh);
            app.begin({}, shadowMap);
            auto casters = drawShadows(app, scene.view(), p, p.lightVP);
            app.end();
            if (!casters)
                return casters;
            app.sample(shadowMap);

            app.bindings = {.cube = shadowMap};
            app.start();
            surface.program.fragment = _materials == Materials::Gltf ? "BistroGltf.frag" : "BistroProbe.frag";
            surface.params = p;
            auto rendered = draw(app, scene.view(), view, shadowMap, stats);
            app.end();
            return rendered;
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
            // Transparent draws need a depth key per instance, even with coarse culling enabled.
            const auto parts = view.byMaterial && _materials != Materials::Gltf ? scene.groups : scene.primitives;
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
                if (_materials == Materials::Gltf)
                {
                    // RenderQueue orders transparent objects back-to-front after all opaque draws.
                    surface.program.blend = material.transparent() ? Blend::Premultiplied : Blend::Opaque;
                    surface.program.depthWrite = !material.transparent();
                    app.bindings.textures[5] = material.occlusion;
                    app.push(material.factors);
                }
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
                        if (_materials == Materials::Gltf)
                            app.push(material.factors);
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
        Materials _materials;
        Render::RenderQueue _queue;
    };
} // namespace Eugenix::Vulkan::Tutorial
