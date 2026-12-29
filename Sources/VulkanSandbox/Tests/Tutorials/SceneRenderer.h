#pragma once

#include "StaticScene.h"
#include "../GfxBenchmark/ColorGrading.h"
#include "../GfxBenchmark/DepthOfField.h"
#include "../GfxBenchmark/MotionBlur.h"
#include "TemporalJitter.h"
#include "Engine/Math/Cubemap.h"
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
        // Matches Frame.specularAA in Bistro.glsl for the camera and local probes.
        enum class SpecularAA { Off, Classic, Filtered };
        SpecularAA specularAA = SpecularAA::Filtered;
        float parallaxDepth{}; // Maximum relief in scene units. Zero retains normal mapping.
        float parallaxShadows = 1.f;
        std::optional<float> mipBias;

        vec2 parallaxSettings() const
        {
            // A disabled relief has no lighting history to invalidate.
            return parallaxDepth > 0.f ? vec2(parallaxDepth, std::clamp(parallaxShadows, 0.f, 1.f)) : vec2(0.f);
        }

        // Material passes reuse Frame.shafts. Keep probe and camera shading
        // in sync without carrying these values into the volumetric pass.
        vec4 materialSampling(float bias, float anisotropy) const
        {
            const auto relief = parallaxSettings();
            return {relief.y, bias, anisotropy, relief.x};
        }

        float cameraMipBias(VkExtent2D raster, VkExtent2D display) const
        {
            if (mipBias)
                return std::clamp(*mipBias, -1.f, 1.f);
            // Half the LOD shift of the geometric mean scale, including rounding.
            const float x = float(raster.width) / display.width;
            const float y = float(raster.height) / display.height;
            return std::clamp(.25f * std::log2(x * y), -1.f, 0.f);
        }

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
            bool operator==(const ReflectionProbe&) const = default;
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
            InstancedScene::LightData lamps;
            vec4 localShadow;
            mat4 rainVP;
            vec4 weather, clouds, wind, shafts;
            // Extra glTF material parameters after the shared Frame prefix.
            vec4 ground, groundDetail, climate, water, waterLight, waterOptics;
            vec4 waterResponse;
            std::array<vec4, 8> impacts;
            vec4 wakeSettings;
            struct Wake
            {
                vec4 bounds, hull, shape;
                std::array<vec4, 7> path;
                bool operator==(const Wake&) const = default;
            };
            std::array<Wake, 3> wakes;
            vec4 lakeFlow;
            vec4 washSettings, washBounds;
            std::array<PropellerWash::Packet, PropellerWash::capacity> wash;

            bool operator==(const Params&) const = default;
        };
        static_assert(offsetof(Params, specularAA) == 204 && offsetof(Params, ground) == 768 && offsetof(Params, impacts) == 880 &&
                      offsetof(Params, wakes) == 1024 && offsetof(Params, lakeFlow) == 1504 &&
                      offsetof(Params, wash) == 1552 && sizeof(Params) == 1936);

        Pass<Params> surface{{"Bistro.vert", "Bistro.frag"}};
        Pass<Params> shadow{{"BistroShadow.vert", "BistroShadow.frag"}};

        struct Weather
        {
            static constexpr uint32_t drops = 10000;
            float wetness{}, rain{}, seconds{};

            bool active() const { return wetness > 0.f || rain > 0.f; }
            vec2 settings() const { return {wetness, rain}; }
        } weather;

        struct LeafLighting
        {
            float transmission = .65f;
            float thickness = 1.f; // Relative optical thickness of the leaf blade.

            vec2 settings() const
            {
                return transmission > 0.f ? vec2(transmission, thickness) : vec2(0.f);
            }

            void apply(Params& p) const
            {
                // glTF positions are unpacked. XY still contain the two wind times, W is IBL.
                p.positionStep.z = thickness;
                p.settings.y = transmission;
            }
        } leaves;

        struct Sun
        {
            vec3 direction;
            mat4 viewProjection; // Vulkan depth [0, 1].
            float lodTexels{};   // Orthographic shadow map. Zero keeps all casters at LOD0.
            std::array<vec4, 2> cascades{}; // XY centre and scale in far NDC, end in view space.
            bool showCascades{};
            float angularRadius{}; // Radians. Zero selects the original 3x3 PCF filter.

            // Square, rotation-invariant bounds for a perspective frustum from the eye to each
            // split. Keep the full light depth range for occluders outside the camera frustum.
            void fitCascades(vec3 eye, vec3 forward, float tanHalfFov, float aspect, float sunWidth,
                             uint32_t resolution, std::array<float, 2> ends)
            {
                const float slope = tanHalfFov * std::sqrt(1.f + aspect * aspect);
                const float centre = std::min(1.f, .5f * (1.f + slope * slope));
                for (size_t i = 0; i < ends.size(); ++i)
                {
                    const auto position = eye + forward * (centre * ends[i]);
                    const auto xy = vec2(viewProjection * vec4(position, 1));
                    const float radius = std::max(centre, slope) * ends[i];
                    // Leave room for rounding and the PCF footprint. Snap in whole texel blocks
                    // so small camera movements preserve the projected positions of static edges.
                    const float scale = .5f * sunWidth * .92f / radius;
                    const float step = 2.f * 32.f / (resolution * scale);
                    cascades[i] = vec4(glm::round(xy / step) * step, scale, ends[i]);
                }
            }

            mat4 projection(uint32_t tile) const
            {
                if (!tile)
                    return viewProjection;
                const auto crop = cascades[tile - 1];
                mat4 transform(1.f);
                transform[0][0] = transform[1][1] = crop.z;
                transform[3][0] = -crop.x * crop.z;
                transform[3][1] = -crop.y * crop.z;
                return transform * viewProjection;
            }
        };

#include "SceneIBL.inl"
#include "SceneExposure.inl"
#include "SceneBloom.inl"
#include "SceneGrading.inl"
#include "SceneDepthOfField.inl"

        static bool supportsDepthPyramid(const RasterLesson& app)
        {
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(app._physicalDevice, VK_FORMAT_R32_SFLOAT, &format);
            constexpr auto required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
            return (format.optimalTilingFeatures & required) == required;
        }

        static unsigned attachmentLimit(const RasterLesson& app)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
            return std::min(props.limits.maxColorAttachments, props.limits.maxFragmentOutputAttachments);
        }

        static bool supportsAttachments(const RasterLesson& app, unsigned count)
        {
            return attachmentLimit(app) >= count;
        }

        static unsigned cameraAttachments(bool ssr, bool ao, bool contacts, bool motion, bool gi = false)
        {
            const unsigned base = ssr ? 4u : (ao || contacts || gi) ? 2u : 1u;
            return base + unsigned(ao) + unsigned(contacts) + unsigned(gi) + unsigned(motion);
        }

        static bool supportsMotion(const RasterLesson& app) { return supportsAttachments(app, 5); }

        struct MotionStream
        {
            // Scene nodes retain their identity across CPU sorting, culling and frame slots.
            Buffer* previousTransforms{};
            std::vector<mat4> previousWorld;
        };

        struct VolumetricLighting
        {
            enum class View { Scene, Scatter, Transmittance, Visibility, Local };
            View view = View::Scene;
            float density = .085f, range = 6.f, falloff = .65f, anisotropy = .4f;
            bool shadows = true, godRays{};
            float shaftStrength = 1.f;
            float localStrength = 1.f;

            float localWeight(const InstancedScene& scene) const
            {
                return density > 0.f && scene.packedLights[0].w > 0.f &&
                       view != View::Transmittance && view != View::Visibility ? localStrength : 0.f;
            }

            float shafts() const { return godRays ? shaftStrength : 0.f; }

            bool projectClouds(const vec3& sun) const
            {
                // A horizontal ray cannot intersect the cloud base from below.
                return shafts() > 0.f && density > 0.f && sun.y >= .04f;
            }

            struct Targets
            {
                Texture *depth{}, *visibility{}, *local{};
            } targets;

            bool debug() const { return view != View::Scene; }
            vec4 settings() const { return {density, range, falloff, anisotropy}; }
        };

        struct ContactShadows
        {
            float length = .16f, thickness = .04f, strength = .85f;
            bool show{};

            struct Targets
            {
                Texture *depth{}, *normals{}, *sunlight{};
            } targets;

            vec4 settings() const { return {length, thickness, strength, 0.f}; }
        };

        struct AmbientOcclusion
        {
            bool temporal = true, show{};
            float radius = .32f, strength = 1.f, historyWeight = .875f;
            MotionStream transforms;

            struct Key
            {
                const InstancedScene* scene;
                uint64_t revision;
                size_t nodes;
                float radius;
                bool jittered, reflections;
                SpecularAA specular;
                float parallaxDepth;
                bool operator==(const Key&) const = default;
            };
            struct Targets
            {
                Texture *depth{}, *normals{}, *indirect{}, *raw{}, *motion{};
                std::array<Texture*, 2> history{};
                mat4 previousVP{0.f};
                std::optional<Key> key;
                uint64_t frames{};
            } targets;

            void resetHistory() { targets.frames = 0; }
            vec4 settings() const { return {radius, strength, float(temporal), historyWeight}; }
        };

        struct ScreenReflections
        {
            float nearPlane = .02f, maxDistance = 4.f, thickness = .025f;
            bool showConfidence{};

            enum class Filter { None, Spatial, Temporal };
            Filter filter = Filter::None;
            float historyWeight = .86f, spatialStrength = 1.f;
            bool motionVectors{}, showMotion{};
            float motionScale = 8.f;
            bool usesMotion() const { return filter == Filter::Temporal && motionVectors; }

            MotionStream transforms;

            // Projection and camera position change during a continuous flight. Only changes
            // to the reflected scene, lighting or trace parameters invalidate the whole image.
            struct HistoryKey
            {
                const InstancedScene* scene;
                uint64_t revision;
                vec4 sun, probeFrame, trace, shadow;
                std::array<ReflectionProbe, 2> probes;
                bool showCascades, motion, jittered;
                vec4 ao, contacts;
                vec2 cloudLighting;
                SpecularAA specular;
                vec2 parallax;
                InstancedScene::LightData lights;
                float localShadowWeight;
                vec4 emission, gi;
                vec2 weather, leaves;
                bool operator==(const HistoryKey&) const = default;
            };

            // Owned by the resize pool, independent of persistent IBL and probe maps.
            struct Targets
            {
                Texture *depth{}, *pyramid{}, *response{}, *normals{}, *specular{}, *resolved{};
                Texture *receiver{}, *motion{};
                std::array<Texture*, 2> history{};
                mat4 previousVP{0.f};
                std::optional<HistoryKey> key;
                uint64_t frames{};
            } targets;

            void resetHistory() { targets.frames = 0; }
        };

        struct TemporalAA
        {
            // Standalone forward uses two colour attachments. With SSR both
            // filters consume the same velocity attachment and node stream.
            MotionStream transforms;
            float historyWeight = .95f;
            float antiGhosting = .85f;
            bool stability = true;
            bool dynamicResolution{};
            struct Key
            {
                const InstancedScene* scene;
                uint64_t revision;
                size_t nodes;
                vec4 sun, environment, trace;
                std::array<ReflectionProbe, 2> probes;
                bool cascades, debugCascades, reflections, objectMotion;
                ScreenReflections::Filter filter;
                vec4 ao, contacts, volume, gi;
                bool volumeShadows;
                float localVolume;
                float shafts;
                vec2 cloudLighting;
                SpecularAA specular;
                vec2 parallax;
                InstancedScene::LightData lights;
                float localShadowWeight;
                vec4 emission;
                vec2 weather, leaves;
                bool operator==(const Key&) const = default;
            };
            struct Targets
            {
                std::array<Texture*, 2> color{}, depth{};
                Texture *motion{}, *displayMotion{}, *weatherColor{};
                bool reconstruct{};
                VkExtent2D previousRaster{};
                unsigned transitionFrames{};
                mat4 previousVP{0.f};
                vec2 jitter{}, previousJitter{};
                std::optional<Key> key;
                uint64_t frames{};
            } targets;

            void resetHistory() { targets.frames = 0; }
        };

        struct GlobalIllumination
        {
            bool temporal = true, show{};
            float radius = 1.5f, strength = 1.f, historyWeight = .9f;
            MotionStream transforms;

            struct Targets
            {
                Texture *depth{}, *normals{}, *receiver{}, *raw{}, *motion{};
                std::array<Texture*, 2> history{};
                mat4 previousVP{0.f};
                std::optional<TemporalAA::Key> key;
                bool jittered{};
                uint64_t frames{};
            } targets;

            void resetHistory() { targets.frames = 0; }
            vec4 settings() const { return {radius, strength, float(temporal), historyWeight}; }
        };

#include "SceneMotionBlur.inl"
#include "SceneDroplets.inl"

        // A material override for assets with a separate depth map. The
        // gallery also supplies matching procedural base colour and normals.
        struct Relief
        {
            size_t material{};
            Imaging::ImageData properties, albedo, normal;
        };

        struct Ground
        {
            uint32_t mesh;
            size_t material;
            std::span<const HeightField::Chunk> chunks;
            const Grove* grove{};
            uint32_t pageCount = 1, horizonMesh = UINT32_MAX, waterMesh = UINT32_MAX;
            uint32_t forestMesh = UINT32_MAX, forestCount{};
            Imaging::ImageData albedo, normal;
            Imaging::ImageData turf, soil, rock;
            const Imaging::ImageData *splat{}, *detail{};
        };

        Result<> uploadGltf(RasterLesson& app, InstancedScene& output, const Assets::Gltf::Scene& source,
                            const mat4& root = mat4(1), const Relief* relief = nullptr,
                            const GrassPatch* grass = nullptr, const Ground* ground = nullptr);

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
            return recordForward(app, scene.mesh, view, sun, shadowMap, [&](const Params& p, ScenePass pass, uint32_t)
            {
                return pass == ScenePass::Shadow ? drawShadows(app, scene.view(), p, p.lightVP)
                                                 : draw(app, scene.view(), view, shadowMap, stats);
            });
        }

        Result<> configureIndirect(RasterLesson& app, InstancedScene& scene)
        {
            const auto& features = app._config.vulkan.features;
            if (!features.drawIndirectFirstInstance || !graphicsCompute(app))
                return {};

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
            scene.gpu.maxStorageRange = props.limits.maxStorageBufferRange;
            scene.gpu.maxGroups = props.limits.maxComputeWorkGroupCount[0];
            scene.gpu.maxDraws = features.multiDrawIndirect ? props.limits.maxDrawIndirectCount : 1;
            if (const auto& terrain = scene.grass.terrain)
            {
                const auto bytes = terrain->planes.size() * sizeof(vec4);
                if (bytes > scene.gpu.maxStorageRange)
                    return {};
                if (scene.pages.empty())
                    EX_ASSIGN(scene.gpu.terrainPlanes, app.storage(bytes, terrain->planes.data()));
            }
            scene.gpuCulling = true;
            EX_TRY(prepareBindless(app, scene, props.limits));
            scene.gpu.depthPyramid = supportsDepthPyramid(app);
            return {};
        }

        Result<> forward(RasterLesson& app, InstancedScene& scene, const SceneView& view,
                         const Sun& sun, Texture* shadowMap, SceneDrawStats& stats, Environment* environment = nullptr,
                         ScreenReflections* ssr = nullptr, TemporalAA* taa = nullptr, AmbientOcclusion* ao = nullptr,
                         ContactShadows* contacts = nullptr, VolumetricLighting* volume = nullptr,
                         DepthOfField* dof = nullptr, MotionBlur* blur = nullptr, GlobalIllumination* gi = nullptr)
        {
            stats = {};
            if (!(leaves.transmission >= 0.f && leaves.transmission <= 1.f &&
                  leaves.thickness >= .1f && leaves.thickness <= 4.f))
                return fail(ErrorKind::InvalidState, "Invalid leaf transmission or optical thickness");
            if (!(weather.wetness >= 0.f && weather.wetness <= 1.f && weather.rain >= 0.f &&
                  weather.rain <= 1.f && std::isfinite(weather.seconds)))
                return fail(ErrorKind::InvalidState, "Invalid wetness, rainfall or weather time");
            if (gi && ((!gi->show && gi->strength == 0.f) || (ao && ao->show) ||
                       (contacts && contacts->show) || (volume && volume->debug())))
            {
                gi->resetHistory();
                gi = nullptr;
            }
            if (volume && volume->debug())
            {
                if (ao)
                    ao->resetHistory();
                ao = nullptr;
                contacts = nullptr;
            }
            else if (volume && (volume->density == 0.f || (gi && gi->show) || (contacts && contacts->show) || (ao && ao->show) ||
                     (ssr && (ssr->showConfidence || (ssr->usesMotion() && ssr->showMotion)))))
                volume = nullptr;

            if (contacts && !contacts->show && contacts->strength == 0.f)
                contacts = nullptr;
            if (contacts && contacts->show && ao)
            {
                ao->resetHistory();
                ao = nullptr;
            }
            if (ao && !ao->show && ao->strength == 0.f)
            {
                ao->resetHistory();
                ao = nullptr;
            }
            if (ao && ao->show)
                contacts = nullptr;
            if ((gi && gi->show) || (ao && ao->show) || (contacts && contacts->show) || (volume && volume->debug()))
            {
                if (taa)
                    taa->resetHistory();
                if (ssr)
                    ssr->resetHistory();
                taa = nullptr;
                ssr = nullptr;
            }
            if (taa && ssr && (ssr->showConfidence || (ssr->usesMotion() && ssr->showMotion)))
            {
                taa->resetHistory();
                taa = nullptr; // Diagnostic views display the original samples.
            }
            if (contacts || gi)
            {
                const bool velocity = blur || taa || (ssr && ssr->usesMotion()) || (ao && ao->temporal) || (gi && gi->temporal);
                const auto count = cameraAttachments(ssr != nullptr, ao != nullptr, contacts != nullptr, velocity, gi != nullptr);
                if (count > 4 && !supportsAttachments(app, count))
                    return fail(ErrorKind::Unsupported, gi ? "Insufficient color attachments for SSGI" :
                                "Insufficient color attachments for contact shadows");
            }
            if (ssr && !environment)
                return fail(ErrorKind::InvalidState, "SSR requires an IBL fallback");
            if (environment)
            {
                EX_TRY(bakeEnvironment(app, *environment, sun));
                const bool project = volume && volume->projectClouds(sun.direction) && environment->clouds.shadows;
                EX_TRY(renderClouds(app, *environment, view, sun, project));
            }
            EX_TRY(scene.update());
            if (scene.groundShading != scene.submittedGroundShading ||
                scene.showGroundLod != scene.submittedGroundLod || scene.grass != scene.submittedGrass ||
                (!scene.wind.sameField(scene.submittedWind) && (scene.wind.active() || scene.submittedWind.active())))
                app._cameraCut = true; // Discontinuous change of shading or geometry.
            auto& state = scene.stats;
            if (sun.cascades[0].z > 0.f)
            {
                if (shadowMap->extent.width != 3 * shadowMap->extent.height ||
                    !(sun.cascades[1].z > 0.f && sun.cascades[0].w > 0.f && sun.cascades[1].w > sun.cascades[0].w))
                    return fail(ErrorKind::InvalidState, "Expected three square CSM tiles and increasing splits");
                state.tileCount = 3;
            }
            const auto width = shadowMap->extent.width / state.tileCount;
            for (uint32_t i = 0; i < state.tileCount; ++i)
            {
                auto& tile = state.tiles[i];
                tile.projection = sun.projection(i);
                tile.rect = {{int32_t(i * width), 0}, {width, shadowMap->extent.height}};
            }
            prepareCulling(app, scene, view, sun);

            EX_TRY(prepareShadows(app, scene, shadowMap));
            auto* lightingMap = state.split ? scene.combinedShadow() : shadowMap;

            const auto capacity = scene.stats.indirect ? scene.streamTail() + scene.gpu.transparent.size()
                                                       : (1 + state.tileCount) * scene.instanceCount();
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
                scene.ordered.reserve(scene.stats.indirect ? scene.gpu.transparent.size()
                                                            : (1 + state.tileCount) * scene.instanceCount());
            }

            // Keep frustum planes, LOD, probes and shadows on the stable camera.
            // Depth prepass and Hi-Z projection must follow the actual raster samples.
            auto rasterVP = view.stableVP;
            if (taa || gi)
            {
                const auto key = lightingKey(scene, sun, environment, ssr, ao, contacts, volume, gi);
                if (gi)
                {
                    auto& t = gi->targets;
                    if (!gi->temporal || app._cameraCut || t.key != key || t.jittered != bool(taa))
                        gi->resetHistory();
                    t.key = key;
                    t.jittered = bool(taa);
                }
                if (taa)
                {
                    if (app._cameraCut || taa->targets.key != key)
                        taa->resetHistory();
                    taa->targets.key = key;
                }
            }
            if (taa)
            {
                if (ssr && !supportsAttachments(app, 5))
                    return fail(ErrorKind::Unsupported, "TAA with SSR requires five color attachments");
                prepareJitter(app, *taa, rasterVP);
            }
            if (scene.stats.indirect)
                EX_TRY(cullInstances(app, scene, view, rasterVP));
            stats.triangles = stats.visibleTriangles = scene.stats.triangles;
            stats.levels = scene.stats.levels;
            shadow.program.vertex = "BistroGltfShadow.vert";
            shadow.program.fragment = "BistroGltfShadow.frag";
            surface.program.vertex = "BistroGltf.vert";
            surface.program.fragment = environment ? "BistroGltfIBL.frag" : "BistroGltf.frag";
            if (environment)
                EX_TRY(updateProbes(app, scene, sun, *environment));
            EX_TRY(updateLocalShadows(app, scene));
            EX_TRY(recordForward(app, scene.mesh, view, sun, shadowMap, [&](const Params& p, ScenePass pass, uint32_t tile)
            {
                if (isShadow(pass))
                    shadow.params = p;
                return drawInstances(app, scene, view, lightingMap, stats, pass, tile);
            }, &scene, environment, ssr, taa, &rasterVP, ao, contacts, volume, dof, blur, gi));

            // CPU-sorted transparent objects occupy the disjoint tail after the GPU lists.
            if (!scene.ordered.empty())
            {
                const auto offset = scene.stats.indirect ? scene.streamTail() : 0;
                const auto stride = sizeof(InstancedScene::Transform);
                EX_TRY(scene.stream->write(scene.ordered.data(), scene.ordered.size() * stride, offset * stride));
            }
            if (scene.cacheShadows)
                for (uint32_t i = 0; i < state.tileCount; ++i)
                    scene.cachedShadow[i] = shadowKey(scene, shadowMap, i);
            scene.dynamicDirty = false;
            scene.submittedWind = scene.wind;
            scene.submittedGrass = scene.grass;
            scene.submittedGroundLod = scene.showGroundLod;
            scene.submittedGroundShading = scene.groundShading;
            return {};
        }

        static Result<> bindMaterial(RasterLesson& app, Pass<Params>& pass, const SceneMaterial& m,
                                     Texture* shadowMap, uint32_t materialMask = 0xf)
        {
            auto& bindings = app.bindings;
            pass.params.material = materialFlags(m);
            // Binding 10 is a material occlusion map only in the glTF path.
            bindings.materialMask = materialMask;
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
        enum class ScenePass { Shadow, StaticShadow, Early, Camera, Opaque, Transparent, Reflection, Shore };

        static bool isShadow(ScenePass pass)
        {
            return pass == ScenePass::Shadow || pass == ScenePass::StaticShadow;
        }

        static InstancedScene::ShadowKey shadowKey(const InstancedScene& scene, Texture* map, uint32_t tile)
        {
            const auto& stats = scene.stats;
            return {map->handle(), stats.tiles[tile].projection, scene.objects.size(), stats.tiles[tile].limit,
                    stats.indirect, stats.bindless, stats.split};
        }

        static Result<> prepareShadows(RasterLesson& app, InstancedScene& scene, Texture* map)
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
            if (stats.split)
            {
                auto*& combined = scene.compositeShadows[stats.tileCount > 1];
                if (!combined || combined->extent.width != map->extent.width ||
                    combined->extent.height != map->extent.height)
                {
                    combined = &app.images.emplace_back();
                    EX_TRY(combined->init(app._device, app._deviceMemoryProperties, map->extent, map->format, 1,
                                          VK_SAMPLE_COUNT_1_BIT, 1, app.imageBarriers, VK_IMAGE_USAGE_TRANSFER_DST_BIT));
                }
            }
            const bool restore = stats.split && (scene.dynamicDirty ||
                                 scene.combinedShadow()->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            for (uint32_t i = 0; i < stats.tileCount; ++i)
            {
                const bool hit = scene.cacheShadows && map->layout == layout &&
                                 scene.cachedShadow[i] == shadowKey(scene, map, i);
                if (!hit)
                {
                    scene.cachedShadow[i].reset();
                    if (stats.split)
                        stats.staticMask |= 1u << i;
                }
                if (!hit || restore)
                    stats.shadowMask |= 1u << i;
            }
            stats.shadowReused = !stats.shadowMask;
            stats.staticReused = stats.split && !stats.staticMask;
            return {};
        }

        static void restoreStaticDepth(RasterLesson& app, Texture* source, Texture* target,
                                       const InstancedScene::Stats& stats)
        {
            if (source->layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
                source->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            target->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            std::array<VkImageCopy, 3> copies{};
            uint32_t count = 0;
            for (uint32_t i = 0; i < stats.tileCount; ++i)
            {
                if (!(stats.shadowMask & (1u << i)))
                    continue;
                auto& copy = copies[count++];
                const auto rect = stats.tiles[i].rect;
                copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
                copy.srcOffset = copy.dstOffset = {rect.offset.x, rect.offset.y, 0};
                copy.extent = {rect.extent.width, rect.extent.height, 1};
            }
            ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyRead, .image = source->handle()});
            ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyWrite, .image = target->handle()});
            vkCmdCopyImage(app.cmd, source->handle(), source->layout, target->handle(), target->layout, count, copies.data());
        }

        Result<> recordForward(RasterLesson& app, const Mesh& mesh, const SceneView& view,
                               const Sun& sun, Texture* shadowMap, auto record, InstancedScene* instances = nullptr,
                               Environment* environment = nullptr, ScreenReflections* ssr = nullptr,
                               TemporalAA* taa = nullptr, const mat4* rasterVP = nullptr,
                               AmbientOcclusion* ao = nullptr, ContactShadows* contacts = nullptr,
                               VolumetricLighting* volume = nullptr, DepthOfField* dof = nullptr,
                               MotionBlur* blur = nullptr, GlobalIllumination* gi = nullptr)
        {
            Params p{};
            p.vp = rasterVP ? *rasterVP : view.stableVP;
            p.eye = view.eye;
            p.sun = vec4(sun.direction, 0);
            p.lightVP = sun.viewProjection;
            p.shadowFilter.w = 1.f;
            if (instances && instances->stats.tileCount > 1)
            {
                p.cascades = sun.cascades;
                p.shadowFilter.w = 1.f / instances->stats.tileCount;
                p.settings.w = float(sun.showCascades);
            }
            if (sun.angularRadius > 0.f)
            {
                // Square orthographic tiles, linear Vulkan depth. Only the receiver shader
                // needs these values, so changing the sun radius keeps cached depth valid.
                const auto rows = transpose(sun.viewProjection);
                const float halfWidth = 1.f / length(vec3(rows[0]));
                const float depthRange = 1.f / length(vec3(rows[2]));
                const float texel = 2.f * halfWidth / shadowMap->extent.height;
                p.shadowFilter.x = std::tan(sun.angularRadius) * depthRange / texel;
                p.shadowFilter.y = 16.f; // Maximum radius in far-map texels.
                p.shadowFilter.z = halfWidth * texel / depthRange;
                p.settings.x = 1.5f * texel; // glTF receiver offset along the normal.
            }
            const float intensity = environment ? environment->intensity : -1.f;
            p.positionStep = instances ? instances->windTimes(intensity) : vec4(1, 1, 1, intensity);
            if (environment)
            {
                p.probeFrame = environment->frame(environment->mode);
                if (environment->cloudy() && environment->clouds.shadows)
                    p.clouds = environment->clouds.parameters();
                if (environment->mode != ProbeMode::Global)
                    for (size_t i = 0; i < p.probes.size(); ++i)
                    {
                        const auto& box = environment->probes[i];
                        p.probes[i] = {vec4(box.origin, box.fade), vec4(box.lower, 0), vec4(box.upper, 0)};
                    }
            }
            p.specularAA = instances ? float(specularAA) : float(SpecularAA::Classic);

            app.select(mesh);
            const bool split = instances && instances->stats.split;
            auto* lightingMap = split ? instances->combinedShadow() : shadowMap;
            if (!instances || !instances->stats.shadowReused)
            {
                // A partial update must preserve the untouched tiles. Dynamic depth always loads
                // the freshly restored static tiles, even on a full atlas rebuild.
                const uint32_t count = instances ? instances->stats.tileCount : 1;
                const auto depthPass = [&](Texture* target, ScenePass pass, uint32_t mask, bool restore)
                {
                    const bool partial = mask != (1u << count) - 1;
                    app.bindings = {};
                    app.begin({}, target, restore || partial);
                    Result<> result{};
                    auto light = p;
                    for (uint32_t i = 0; i < count; ++i)
                    {
                        if (!(mask & (1u << i)))
                            continue;
                        if (count > 1)
                        {
                            const auto& tile = instances->stats.tiles[i];
                            light.lightVP = tile.projection;
                            const auto rect = tile.rect;
                            if (partial && !restore)
                            {
                                VkClearAttachment depth{};
                                depth.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                                depth.clearValue.depthStencil.depth = 1.f;
                                const VkClearRect clear{rect, 0, 1};
                                vkCmdClearAttachments(app.cmd, 1, &depth, 1, &clear);
                            }
                            const VkViewport viewport{float(rect.offset.x), float(rect.offset.y),
                                                      float(rect.extent.width), float(rect.extent.height), 0.f, 1.f};
                            vkCmdSetViewport(app.cmd, 0, 1, &viewport);
                            vkCmdSetScissor(app.cmd, 0, 1, &rect);
                        }
                        result = record(light, pass, i);
                        if (!result)
                            break;
                    }
                    app.end();
                    return result;
                };
                if (split)
                {
                    if (instances->stats.staticMask)
                        EX_TRY(depthPass(shadowMap, ScenePass::StaticShadow, instances->stats.staticMask, false));
                    restoreStaticDepth(app, shadowMap, lightingMap, instances->stats);
                }
                EX_TRY(depthPass(lightingMap, ScenePass::Shadow, instances ? instances->stats.shadowMask : 1u, split));
                app.sample(lightingMap);
            }

            if (instances)
            {
                applyWeather(p, false);
                leaves.apply(p);
                p.ground = instances->groundShading.parameters();
                p.groundDetail = instances->groundShading.details();
                p.climate = instances->groundShading.climate;
                p.water = instances->groundShading.water;
                p.water.w = weather.seconds;
                p.lakeFlow = vec4(instances->interaction.displacement, 0.f, 0.f);
                if (!instances->showGroundLod && p.ground.x != 3.f && p.climate.w != 2.f && p.settings.w == 0.f)
                    p.waterLight = vec4(instances->groundShading.waterLight, 0.f, 0.f);
                p.waterOptics = vec4(instances->groundShading.waterOptics, 0.f, 0.f);
                p.lamps = instances->packedLights;
                p.wind = instances->emission.parameters(); // glTF keeps emission independent of vertex deformation.
                p.localShadow = localShadowParams(*instances);
                p.shafts = materialSampling(cameraMipBias(app.color->extent, app.extent), app.materialAnisotropy);
            }
            const auto bindLighting = [&]
            {
                app.bindings = {.cube = lightingMap};
                if (instances)
                {
                    app.bindings.groundMaps = instances->groundMaps;
                    app.bindings.localDepth = (weather.active() || p.localShadow.x > 0.f) ?
                                              instances->localShadowAtlas() : lightingMap;
                }
                if (environment)
                    bindEnvironment(app, *environment, environment->mode != ProbeMode::Global);
            };
            bindLighting();
            surface.program.blend = Blend::Opaque;
            surface.program.depthWrite = true;
            surface.params = p;
            const bool temporal = instances && instances->stats.temporal;
            auto* depth = temporal ? instances->occlusion.depth : app.depth;
            if (ssr)
            {
                EX_TRY(prepareSSR(app, *ssr, temporal));
                if (!temporal)
                    depth = ssr->targets.depth;
                if ((ssr->usesMotion() || blur) && !taa && !supportsAttachments(app, 5))
                    return fail(ErrorKind::Unsupported, "Motion vectors require five color attachments");
                prepareSSRHistory(app, *instances, *environment, *ssr, p, sun.showCascades, taa != nullptr, ao, contacts, gi);
                surface.program.fragment = "BistroGltfSSR.frag";
            }

            const bool velocity = blur || taa || (ssr && ssr->usesMotion()) || (ao && ao->temporal) || (gi && gi->temporal);
            if (ao)
            {
                if (ssr && !supportsAttachments(app, velocity ? 6 : 5))
                    return fail(ErrorKind::Unsupported, velocity ?
                                "GTAO with SSR and velocity requires six color attachments" :
                                "GTAO with SSR requires five color attachments");
                EX_TRY(prepareGTAO(app, *instances, *ao, temporal, ssr != nullptr, taa != nullptr, view.focalPixels));
                if (!temporal && !ssr)
                    depth = ao->targets.depth;
            }

            if (contacts)
            {
                EX_TRY(prepareContacts(app, *contacts, temporal, ssr || ao, view.focalPixels));
                if (!temporal && !ssr && !ao)
                    depth = contacts->targets.depth;
            }

            if (gi)
            {
                if (environment && environment->refreshed)
                    gi->resetHistory();
                EX_TRY(prepareSSGI(app, *gi, temporal, ssr || ao || contacts, view.focalPixels));
                if (!temporal && !ssr && !ao && !contacts)
                    depth = gi->targets.depth;
            }

            if (volume)
            {
                const bool sharedDepth = temporal || ssr || ao || contacts || gi;
                EX_TRY(prepareVolume(app, *volume, sharedDepth, *instances));
                if (!sharedDepth)
                    depth = volume->targets.depth;
            }

            const bool upscale = taa && taa->targets.reconstruct;
            const bool focus = dof && dof->active();
            if (focus)
                dof->targets.motionDepth = upscale;
            if (focus && !upscale)
            {
                // Default depth/stencil has no sampled usage. Reuse an existing D32 target whenever possible.
                auto& t = dof->targets;
                if (depth == app.depth)
                {
                    if (!t.depth)
                        EX_ASSIGN(t.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
                    depth = t.depth;
                }
                t.camera = depth;
            }

            const bool lake = instances && p.water.y > 0.f;
            const bool submerged = lake && p.eye.y < p.water.x;
            const bool optics = lake && (p.waterOptics.x > 0.f || p.waterOptics.y > 0.f);
            const bool debugView = (gi && gi->show) || (ao && ao->show) || (contacts && contacts->show) ||
                                   (ssr && (ssr->showConfidence || (ssr->usesMotion() && ssr->showMotion)));
            const bool composite = !debugView && (!volume || !volume->debug());
            float waterline = 0.f;
            if (lake && composite && !instances->showGroundLod && p.ground.x != 3.f &&
                p.climate.w != 2.f && p.settings.w == 0.f)
            {
                const auto& shading = instances->groundShading;
                const bool mask = shading.underwaterView == HeightField::Shading::UnderwaterTIR;
                const bool sceneView = optics && shading.underwaterView == HeightField::Shading::UnderwaterScene;
                if (sceneView && std::abs(p.eye.y - p.water.x) < shading.waterlineRadius)
                    waterline = shading.waterlineRadius;
                if (submerged && (mask || sceneView))
                {
                    p.waterLight.z = shading.underwaterIOR;
                    p.waterLight.w = float(mask);
                }
            }

            // Both culling jobs consume the original candidates before the
            // opaque pass. Only stable camera changes affect the cache keys.
            bool waterOptics = optics && !submerged;
            const bool planarWater = optics && instances->groundShading.planarWater && p.waterOptics.x > 0.f &&
                                     (!submerged || (p.waterLight.z > 0.f && p.waterLight.w == 0.f));
            if (instances)
            {
                auto& targets = instances->waterTargets;
                const bool shore = p.waterLight.z > 0.f && p.waterLight.w == 0.f &&
                                   instances->groundShading.planarWater && p.waterOptics.y > 0.f;
                targets.contribution = submerged && (planarWater || shore) ?
                                       waterContribution(p, view.stableVP) : vec2(0.f);
                uint32_t bottomPeriod{};
                EX_TRY(scheduleMirror(app, *instances, p, view.stableVP, environment, planarWater && composite, bottomPeriod));
                EX_TRY(scheduleShore(app, *instances, p, view.stableVP, environment, shore, bottomPeriod));
                targets.pacing.record(targets.action, targets.shoreAction);
                if (instances->waterTargets.action == MirrorAction::Outside)
                    waterOptics = false;
            }
            // Surface impulses are view-independent, but never part of a
            // planar capture. Publish them only after computing the cache keys.
            if (lake)
                updateWaterImpacts(*instances, p, app.delta, app._cameraCut, composite);
            const bool splash = lake && !submerged && p.waterResponse.z > 0.f &&
                                ((p.waterResponse.x > 0.f && p.impacts[0].z < .68f) || p.washSettings.w > 0.f);
            const bool waterSnapshot = waterOptics && (!planarWater || p.waterOptics.y > 0.f);
            const bool waterScatter = lake && composite && (p.waterLight.y > 0.f || p.waterLight.z > 0.f) &&
                                      (submerged || waterline > 0.f || instances->waterTargets.action != MirrorAction::Outside);
            const bool waterDepth = waterSnapshot || waterScatter || waterline > 0.f;
            if (waterDepth && depth == app.depth)
            {
                auto& sampled = instances->waterTargets.depth;
                if (!sampled)
                    EX_ASSIGN(sampled, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
                depth = sampled;
            }

            // One raster-to-raster velocity and node stream for all temporal consumers.
            MotionStream* stream{};
            Texture* motion{};
            if (velocity)
            {
                stream = ssr ? &ssr->transforms : taa ? &taa->transforms :
                         ao && ao->temporal ? &ao->transforms :
                         gi && gi->temporal ? &gi->transforms : &blur->transforms;
                auto& target = ssr ? ssr->targets.motion : taa ? taa->targets.motion :
                               ao && ao->temporal ? ao->targets.motion :
                               gi && gi->temporal ? gi->targets.motion : blur->targets.motion;
                EX_TRY(prepareMotion(app, *instances, *stream, target));
                motion = target;
                surface.program.vertex = "BistroGltfMotion.vert";
                surface.program.fragment = ssr ? "BistroGltfMotion.frag" :
                                           environment ? "BistroGltfVelocityIBL.frag" : "BistroGltfVelocity.frag";
                const auto previous = [](const auto& t) { return t.frames ? t.previousVP : mat4(0.f); };
                surface.params.inverseVP = taa ? previous(taa->targets) :
                    ssr && ssr->usesMotion() ? previous(ssr->targets) :
                    ao && ao->temporal ? previous(ao->targets) :
                    gi && gi->temporal ? previous(gi->targets) : blur->targets.previousVP;
                if (blur)
                {
                    blur->targets.source = motion;
                    const bool valid = !app._cameraCut && surface.params.inverseVP != mat4(0.f);
                    blur->advance(view, *instances, *stream, p.vp, taa ? taa->targets.jitter : vec2(0.f), valid);
                }
                app.bindings.extra = stream->previousTransforms;
            }
            if (ao || contacts || gi)
            {
                auto& fragment = surface.program.fragment;
                fragment = ssr ? "BistroGltfSSR" : environment ? "BistroGltfIBL" : "BistroGltf";
                if (ao)
                    fragment += "GTAO";
                if (contacts)
                    fragment += "Contact";
                if (gi)
                    fragment += "SSGI";
                fragment += velocity ? "Motion.frag" : ".frag";
            }

            // Keep the same attachment order for early and late visibility.
            auto* normals = ssr ? ssr->targets.normals : ao ? ao->targets.normals :
                            contacts ? contacts->targets.normals : gi ? gi->targets.normals : nullptr;
            std::array<Texture*, ResourceEvents::maxColors> colors{};
            size_t count = 0;
            if (ssr)
            {
                colors[count++] = ssr->targets.response;
                colors[count++] = normals;
                colors[count++] = ssr->targets.specular;
            }
            colors[count++] = app.color;
            if (normals && !ssr)
                colors[count++] = normals;
            if (ao)
                colors[count++] = ao->targets.indirect;
            if (contacts)
                colors[count++] = contacts->targets.sunlight;
            if (gi)
                colors[count++] = gi->targets.receiver;
            if (velocity)
                colors[count++] = motion;
            const auto beginCamera = [&](bool load)
            {
                app.beginTargets({colors.data(), count}, depth, load);
            };
            if (temporal)
            {
                beginCamera(false);
                auto early = record(p, ScenePass::Early, 0);
                app.end();
                if (!early)
                    return early;

                EX_TRY(cullLate(app, *instances));
                app.barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            }
            beginCamera(temporal);
            const bool rain = instances && weather.rain > 0.f;
            const bool separate = ssr || taa || ao || contacts || gi || volume || blur || rain || waterOptics || waterScatter ||
                                  waterline > 0.f || splash;
            auto rendered = record(p, separate ? ScenePass::Opaque : ScenePass::Camera, 0);
            app.end();
            if (!rendered || !separate)
                return rendered;

            if (ssr || ao || contacts || gi || volume || waterDepth)
            {
                // Vulkan depth is [0,1]. Presentation flips Y after compositing.
                mat4 toVulkan(1.f);
                toVulkan[2][2] = toVulkan[3][2] = .5f;
                p.inverseVP = inverse(toVulkan * p.vp);
            }
            if (ao)
                EX_TRY(resolveGTAO(app, *ao, depth, normals, motion, view.focalPixels, p));
            if (contacts)
                EX_TRY(resolveContacts(app, *contacts, depth, normals, view.focalPixels, taa, p));
            if (gi)
                EX_TRY(resolveSSGI(app, *gi, depth, normals, motion, view.focalPixels, p));
            if (ssr)
                EX_TRY(resolveSSR(app, *ssr, depth, p));
            if (velocity)
            {
                for (size_t i = 0; i < instances->graph.size(); ++i)
                {
                    const auto& node = instances->graph[i];
                    stream->previousWorld[i] = node.worldVisible ? node.world : mat4(0.f);
                }
                surface.program.vertex = "BistroGltf.vert";
            }
            if (debugView)
                return {};

            auto* opaqueWaterSource = app.result;
            vec2 matter{};
            if (waterScatter)
            {
                if (p.waterLight.z > 0.f && p.waterLight.w == 0.f)
                    matter = {instances->groundShading.particleDensity, instances->particleSeconds};
                if (submerged && instances->waterTargets.action == MirrorAction::Capture)
                {
                    bindLighting();
                    EX_TRY(captureWater(app, *instances, lightingMap, environment, p, p.vp));
                }
                if (instances->waterTargets.shoreAction == MirrorAction::Capture)
                {
                    bindLighting();
                    EX_TRY(captureWater(app, *instances, lightingMap, environment, p, view.stableVP, true));
                }
                // Fade the eye-local medium before crossing into the air.
                if (waterline > 0.f)
                    matter.x *= glm::smoothstep(0.f, .5f * waterline, p.water.x - p.eye.y);
                EX_TRY(scatterWater(app, *instances, depth, lightingMap, environment, p, matter, taa != nullptr, waterline));
            }
            if (waterline > 0.f)
                EX_TRY(resolveWaterline(app, *instances, opaqueWaterSource, depth, p, waterline));

            // BLEND has no single depth or normal. Keep opaque velocity, composite
            // the sorted tail in HDR, then resolve coverage before sky and tone mapping.
            if ((!volume || !volume->debug()) &&
                std::ranges::any_of(instances->materials, [](const auto& m) { return m.transparent(); }))
            {
                surface.program.fragment = environment ? "BistroGltfIBL.frag" : "BistroGltf.frag";
                if (waterOptics)
                {
                    EX_TRY(prepareWaterOptics(app, *instances, depth, environment, p));
                    if (planarWater)
                    {
                        if (instances->waterTargets.action == MirrorAction::Capture)
                        {
                            bindLighting();
                            EX_TRY(captureWater(app, *instances, lightingMap, environment, p, view.stableVP));
                        }
                        else if (instances->waterTargets.action == MirrorAction::Reproject)
                            EX_TRY(reprojectMirror(app, *instances, view.stableVP));
                        p.waterOptics.w = mirrorScale;
                    }
                    surface.program.fragment = environment ? "BistroGltfWaterIBL.frag" : "BistroGltfWater.frag";
                }
                surface.params = p;
                // Only the transparent lake needs the port radius. Keep it
                // out of the capture keys and the TIR diagnostic.
                if (waterline > 0.f && !submerged)
                    surface.params.waterLight.w = -waterline;
                bindLighting();
                if (waterOptics)
                {
                    // Planar lookup follows the stable capture. Keep p.inverseVP
                    // intact for the subsequent fog and camera effects.
                    if (planarWater)
                        surface.params.inverseVP = view.stableVP;
                    // Opaque splat and detail maps are unused by transparent objects.
                    const auto& t = instances->waterTargets;
                    auto* source = waterSnapshot ? t.snapshot : t.reflection();
                    app.bindings.groundMaps = {source, p.waterOptics.z > 0.f ? t.clouds : source};
                }
                app.begin({app.result}, depth, true);
                auto transparent = record(p, ScenePass::Transparent, 0);
                app.end();
                if (!transparent)
                    return transparent;
            }
            if (volume)
                EX_TRY(resolveVolume(app, *volume, depth, lightingMap, taa, environment, *instances, p));
            if (taa)
            {
                // With TSR the same surface sample supplies both lens passes at display resolution.
                EX_TRY(resolveTAA(app, *taa, motion, p.vp, upscale && (blur || focus)));
                if (focus && upscale)
                    dof->targets.camera = taa->targets.displayMotion;
                if (blur && upscale)
                    blur->targets.source = taa->targets.displayMotion;
            }
            const bool streaksVisible = rain && !(volume && volume->debug()) && !sun.showCascades;
            if (streaksVisible || (taa && matter.x > 0.f) || splash)
            {
                p.vp = view.stableVP;
                // Rings travel with the water. Airborne drops retain their
                // launch position (also the deterministic particle seed).
                if (splash)
                {
                    const auto& water = instances->interaction;
                    for (uint32_t i = 0; i < water.count; ++i)
                    {
                        p.impacts[i].x = water.launch[i].x;
                        p.impacts[i].y = water.launch[i].y;
                    }
                    for (uint32_t i = 0; i < uint32_t(p.washSettings.w); ++i)
                    {
                        p.wash[i].source.x = water.engine.launch[i].x;
                        p.wash[i].source.y = water.engine.launch[i].y;
                    }
                }
                auto* shelter = streaksVisible ? instances->localShadowAtlas() : nullptr;
                EX_TRY(drawWeather(app, depth, shelter, lightingMap, taa, motion, p, matter, splash));
            }
            return {};
        }

        Pass<Params> cameraDepth{{"BistroGltfDepth.vert", "BistroGltfBindlessShadow.frag"}};

#include "SceneIndirect.inl"
#include "SceneRain.inl"
#include "SceneLocalShadows.inl"
#include "SceneWater.inl"
#include "SceneProbes.inl"
#include "SceneSSR.inl"
#include "SceneTAA.inl"
#include "SceneGTAO.inl"
#include "SceneSSGI.inl"
#include "SceneContacts.inl"
#include "SceneVolume.inl"

        Result<> bindInstanceMaterial(RasterLesson& app, const SceneMaterial& material, Texture* shadowMap,
                                      bool depthOnly, Texture* planar = nullptr)
        {
            app.push(material.factors);
            if (depthOnly)
            {
                app.bindings.materialMask = 1;
                app.bindings.textures[0] = material.albedo;
                EX_TRY(app.bindDraw());
            }
            else
            {
                surface.program.blend = material.transparent() ? Blend::Premultiplied : Blend::Opaque;
                surface.program.depthWrite = !material.transparent();
                // The water material reuses binding 10 without material LOD bias.
                app.bindings.textures[5] = planar ? planar : material.occlusion;
                EX_TRY(bindMaterial(app, surface, material, shadowMap, planar ? 0xf : 0xf | (1u << 5)));
            }
            return {};
        }

        // Use the same queue and stream for both passes. A shadow draw can see objects outside the camera.
        Result<> drawInstances(RasterLesson& app, InstancedScene& scene, const SceneView& view,
                               Texture* shadowMap, SceneDrawStats& stats, ScenePass stage, uint32_t tile)
        {
            const bool depthOnly = isShadow(stage);
            auto& pass = depthOnly ? shadow : surface;
            app.use(pass);
            app.bindings.instances = scene.stream;
            auto& queueStats = app._stats.queue;
            queueStats.supportsInstancing = true;
            const bool indirect = scene.stats.indirect;
            if (indirect && stage != ScenePass::Transparent)
            {
                EX_TRY(drawIndirect(app, scene, shadowMap, stats, stage, tile));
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
                if (!node.worldVisible || ((depthOnly || stage == ScenePass::Opaque) && transparent) ||
                    (stage == ScenePass::Transparent && !transparent))
                    continue;

                auto root = scene.instance(object.node, object.mesh, object.material);
                auto bounds = scene.ranges[object.mesh].bounds;
                if (object.mesh == scene.grass.mesh)
                {
                    // CPU fallback culls the entire patch. Cover every random scale and rotation.
                    bounds = {vec3(0, .24f, 0), vec3(.5f * scene.grass.width + .12f, .25f,
                                                       .5f * scene.grass.depth + .12f)};
                    if (scene.grass.terrain)
                    {
                        // +/-1 elevation, plus the vertical reach of a sheared blade.
                        bounds.extents.y += 1.f + .12f * std::sqrt(scene.grass.slopeLimit());
                    }
                    root.bend *= 1.3f * scene.grass.height;
                }
                bounds = scene.padded(bounds, root);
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
                    scene.appendInstances(scene.ordered, item.dataIndex, item.mesh, item.material);
                const auto count = uint32_t(scene.ordered.size()) - start;
                if (!count)
                    continue; // Entire patch rejected by slope or cover.
                if (!depthOnly && scene.showGroundLod && scene.isGround(first.mesh))
                    for (uint32_t i = 0; i < count; ++i)
                        scene.ordered[start + i].normalY.w = 128.f; // Direct rendering uses LOD0.

                const bool mirror = stage == ScenePass::Transparent && surface.params.waterOptics.w > 0.f &&
                                    (material.factors.flags.y & 128u) != 0u;
                EX_TRY(bindInstanceMaterial(app, material, shadowMap, depthOnly, mirror ? scene.waterTargets.reflection() : nullptr));

                const bool query = mirror && scene.waterTargets.query;
                if (query)
                    vkCmdBeginQuery(app.cmd, scene.waterQueries, app._frameIndex, 0);
                const auto step = queueStats.autoInstance ? count : 1u;
                for (uint32_t i = 0; i < count; i += step)
                    app.drawIndexedBound(range.count, step, range.first, 0, offset + start + i);
                if (query)
                {
                    vkCmdEndQuery(app.cmd, scene.waterQueries, app._frameIndex);
                    scene.waterTargets.pending[app._frameIndex] = true;
                    scene.waterTargets.query = false;
                }

                if (depthOnly)
                {
                    scene.stats.tiles[tile].levels[0] += count;
                    scene.stats.tiles[tile].triangles += count * (range.count / 3);
                    scene.stats.shadowCasters += count;
                    scene.stats.shadowLevels[0] += count;
                    scene.stats.shadowTriangles += count * (range.count / 3);
                    scene.stats.shadowDraws += count / step;
                }
                else
                {
                    if (scene.isGround(first.mesh))
                    {
                        scene.stats.groundLevels[0] += count;
                        scene.stats.groundTriangles += count * (range.count / 3);
                    }
                    if (first.mesh == scene.grass.mesh)
                        scene.stats.grassLevels[0] += count;
                    scene.stats.countGrove(scene.groveMaterials, first.material, 0, count);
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
