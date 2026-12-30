#pragma once

#include "Grove.h"
#include "PropellerWash.h"
#include <bit>
#include <optional>
#include "Render/Vulkan/ProfilingEncoder.h"
#include "Render/Vulkan/RenderScene.h"
#include "Engine/Scene/SceneGraph.h"
#include "Engine/Render/RenderQueueStats.h"

namespace Eugenix::Vulkan::Tutorial
{
    struct InstancedScene
    {
        // Apply one linear RGB multiplier to all materials or to one
        // specific slot. The uploaded textures and bindless table stay immutable.
        struct Emission
        {
            int material = -1;
            float strength = 1.f;
            vec3 tint{1.f};

            vec4 parameters() const { return {tint * strength, float(material)}; }
            vec3 multiplier(int index) const
            {
                return material < 0 || material == index ? tint * strength : vec3(1.f);
            }
        } emission;

        // World-space lights for the forward pass and static reflection probes.
        struct LocalLight
        {
            enum class Type { Off, Point, Spot };
            Type type{};
            vec3 position{};
            float range = 3.f;
            vec3 color{1.f}; // Linear RGB
            float intensity = 1.f;
            vec3 target{};
            float innerDegrees = 18.f, outerDegrees = 32.f; // Cone half angles
            int emissionMaterial = -1; // Optionally follow this material's multiplier.
        };

        // Three vec4s per light fit in Frame.lamps without changing the Bistro ABI.
        static constexpr size_t maxLights = 4;
        using LightData = std::array<vec4, 3 * maxLights>;
        std::array<LocalLight, maxLights> lights{};
        float lightIntensity = 1.f;
        LightData packedLights{};
        float localShadowStrength = 1.f;

        float localShadowWeight() const
        {
            return packedLights[0].w > 0.f ? std::clamp(localShadowStrength, 0.f, 1.f) : 0.f;
        }

        Texture* localShadowAtlas() const { return localMaps.atlas; }
        uint32_t localShadowBuilds() const { return localMaps.builds; }

        Status packLights()
        {
            packedLights = {};
            if (emission.material < -1 || (emission.material >= 0 && size_t(emission.material) >= materials.size()) ||
                !(emission.strength >= 0.f && emission.strength <= 16.f) ||
                !all(greaterThanEqual(emission.tint, vec3(0.f))) || !all(lessThanEqual(emission.tint, vec3(1.f))))
                return fail(ErrorKind::InvalidState, "Invalid emissive material index, strength or tint");
            if (!(lightIntensity >= 0.f && std::isfinite(lightIntensity)))
                return fail(ErrorKind::InvalidState, "Invalid local light multiplier");

            size_t offset = 0;
            for (const auto& light : lights)
            {
                if (light.type == LocalLight::Type::Off || lightIntensity == 0.f || light.intensity == 0.f)
                    continue;

                auto radiance = light.color * (light.intensity * lightIntensity);
                if (light.emissionMaterial >= 0)
                {
                    if (size_t(light.emissionMaterial) >= materials.size())
                        return fail(ErrorKind::InvalidState, "Invalid light emission material");
                    radiance *= emission.multiplier(light.emissionMaterial);
                    if (radiance == vec3(0.f))
                        continue;
                }
                if (!(light.range > 0.f && std::isfinite(light.range) && light.intensity > 0.f) ||
                    any(isnan(light.position)) || any(isinf(light.position)) || any(isnan(radiance)) ||
                    any(isinf(radiance)) || any(lessThan(radiance, vec3(0))))
                    return fail(ErrorKind::InvalidState, "Invalid local light");

                vec4 cone(0, 0, 0, -1); // Negative outer cosine selects a point light.
                float inner = 1.f;
                if (light.type == LocalLight::Type::Spot)
                {
                    if (!(light.innerDegrees >= 0.f && light.innerDegrees < light.outerDegrees &&
                          light.outerDegrees < 90.f))
                        return fail(ErrorKind::InvalidState, "Invalid spot light cone");
                    const auto axis = light.target - light.position;
                    const float length2 = dot(axis, axis);
                    if (!std::isfinite(length2))
                        return fail(ErrorKind::InvalidState, "Invalid spot light target");
                    if (length2 < 1e-8f)
                        continue; // An editor drag can take the target through the light.
                    cone = vec4(axis / std::sqrt(length2), std::cos(radians(light.outerDegrees)));
                    inner = std::cos(radians(light.innerDegrees));
                }
                packedLights[offset++] = vec4(light.position, light.range);
                packedLights[offset++] = vec4(radiance, inner);
                packedLights[offset++] = cone;
            }
            return {};
        }

        struct Range
        {
            uint32_t first, count;
            Math::BoundingBox bounds;
            Geometry::MeshLods lods{};
            bool forest{};
            uint32_t impostorMaterial = UINT32_MAX;
            uint32_t morphIndices{}; // Common refinement immediately after LOD2.
        };

        struct Object
        {
            size_t node;
            uint32_t mesh, material;
        };

        // std430, binding 2. normalX.w stores a one-based node ID with the determinant sign.
        struct alignas(16) Transform
        {
            mat4 world;
            vec4 normalX, normalY;
            vec3 normalZ;
            uint32_t materialIndex{};
            vec4 bend{}; // Scaled wind XZ, local root Y, reciprocal height.
        };
        static_assert(offsetof(Transform, materialIndex) == 108 && offsetof(Transform, bend) == 112 &&
                      sizeof(Transform) == 128);

        struct Wind
        {
            int material = -1;
            float strength{}, azimuth = -20.f, seconds{};

            bool active() const { return material >= 0 && strength > 0.f; }
            bool sameField(const Wind& other) const
            {
                return material == other.material && strength == other.strength && azimuth == other.azimuth;
            }
        } wind;

        // Call before configureIndirect() snapshots the material table. The same
        // sidedness is used by forward shading, camera depth and all shadow views.
        Status markFoliage(size_t index)
        {
            if (index >= materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF foliage material index");
            auto& m = materials[index];
            m.foliage = true;
            m.doubleSided = true;
            m.factors.flags.x = 1;
            return {};
        }

        HeightField::Shading groundShading, submittedGroundShading;
        float particleSeconds{};
        struct WaterInteraction
        {
            struct Contact
            {
                vec3 previous{};
                float halfHeight{};
                vec2 last{};
                bool valid{};
            };

            // Only the imported subject participates. Streamed terrain and
            // vegetation pages can move in the graph without touching water.
            std::vector<Contact> objects;

            // When buoyancy is active, only one primitive per body reports
            // water contact, using the combined bounds and unrocked course.
            struct Hull
            {
                Math::BoundingBox box;
                vec2 course;
            };
            std::vector<std::optional<Hull>> hulls;
            struct Wake
            {
                size_t object{};
                vec2 forward{};
                float length{}, beam{};
                std::array<vec4, 7> path{}; // Stern XZ, age and speed at emission.
                uint32_t count{};
            };
            std::array<Wake, 3> wakes{};
            float trail = 1.f, bow = 1.f, foam = 1.f;
            uint32_t activeWakes{}, wakeSamples{};
            Contact camera;
            std::optional<vec2> click, scripted;
            float ripples = 1.f, splashes = 1.f;
            std::array<vec4, 8> hits{};
            std::array<vec2, 8> launch{};
            std::array<vec3, 8> collisions{}; // Contact XZ and power for this frame.
            uint32_t collisionCount{}, collisionSplashes{};
            vec2 current{}, displacement{};
            PropellerWash engine;

            // Move existing disturbances before sampling the water for
            // buoyancy. Integrate changes of current without phase jumps.
            void advect(float seconds)
            {
                const vec2 shift = current * seconds;
                if (shift == vec2(0.f))
                    return;
                displacement += shift;
                for (uint32_t i = 0; i < count; ++i)
                    hits[i] += vec4(shift, 0.f, 0.f);
                for (auto& wake : wakes)
                    for (uint32_t i = 0; i < wake.count; ++i)
                        wake.path[i] += vec4(shift, 0.f, 0.f);
            }
            uint32_t count{}, clicks{}, crossings{}, strokes{}, rejected{};
        } interaction;

        std::optional<Object> waterObject;
        GpuQueryPool waterQueries; // Owned by the viewer, survives render target recreation.
        uint64_t dynamicRevision{};
        // Each DRS level retains its own two sizes. Swap bindings only, as
        // earlier frames can still reference either color/depth pair.
        struct CaptureScale
        {
            Texture *spareColor{}, *spareDepth{};
            bool quarter{};

            void select(bool reduced, Texture*& color, Texture*& depth)
            {
                if (quarter == reduced)
                    return;
                std::swap(color, spareColor);
                std::swap(depth, spareDepth);
                quarter = reduced;
            }
        };
        struct WaterImages
        {
            CaptureScale bottomScale, shoreScale;
            Texture *air{}, *airDepth{}, *shafts{}, *waterline{};
            Texture *depth{}, *scattered{}, *snapshot{}, *clouds{}, *planar{}, *planarDepth{}, *reprojected{};
        };
        struct CaptureStats
        {
            uint32_t draws{}, captures{}, reused{}, age{};
            uint32_t reducedCaptures{};
            uint64_t capturedPixels{};
            bool gpu{}, feedback{}, reported{}, valid{};
            std::array<uint32_t, 3> levels{};
            uint64_t triangles{};
        };
        struct WaterTargets : WaterImages, CaptureStats
        {
            enum class Action { Off, Capture, Reuse, Outside, Occluded, Reproject };
            Action action{};
            uint32_t outside{}, occluded{}, reprojections{};
            uint32_t bottomCaptures{}, bottomReused{};
            vec2 contribution{};
            mat4 bottomVP{1.f};
            CaptureStats shore;
            Action shoreAction{};
            struct CapturePacing
            {
                uint32_t both{}, bottomOnly{}, shoreOnly{}, neither{}, advanced{};

                void record(Action bottom, Action shore)
                {
                    if ((bottom != Action::Capture && bottom != Action::Reuse) ||
                        (shore != Action::Capture && shore != Action::Reuse))
                        return;

                    if (bottom == Action::Capture)
                        ++(shore == Action::Capture ? both : bottomOnly);
                    else
                        ++(shore == Action::Capture ? shoreOnly : neither);
                }
            } pacing;
            Push airView{};
            Texture* reflection() const { return action == Action::Reproject ? reprojected : planar; }
            bool query{}, hidden{};
            std::array<bool, Swapchain::MAX_FRAMES_IN_FLIGHT> pending{};
            void invalidate() { valid = shore.valid = false; }
        } waterTargets;
        Buffer *waterStream{}, *airStream{};
        std::array<Texture*, 2> groundMaps{};
        float impostorPixels{};
        uint32_t forestTree{};
        bool showGroundLod{};
        struct GroundPage
        {
            size_t node{};
            std::shared_ptr<HeightField> field;
            Buffer* planes{};
        };
        std::vector<GroundPage> pages;

        // Buoyancy runs after streaming and before graph.update(). Read the
        // latest local edits without consuming dirty flags or revising nodes.
        mat4 pendingWorld(size_t id) const
        {
            mat4 world = graph[id].local;
            for (auto parent = graph[id].parent; parent; parent = graph[*parent].parent)
                world = graph[*parent].local * world;
            return world;
        }

        std::optional<float> lakeBed(vec2 xz, vec2* gradient = nullptr) const
        {
            for (const auto& page : pages)
            {
                const auto& node = graph[page.node];
                const vec3 origin(node.dirty ? pendingWorld(page.node)[3] : node.world[3]);
                const vec2 local = xz - vec2(origin.x, origin.z);
                if (page.field && glm::all(glm::lessThanEqual(abs(local), vec2(HeightField::extent))))
                {
                    const auto plane = page.field->sample(local);
                    if (gradient)
                        *gradient = vec2(plane.y, plane.z);
                    return origin.y + plane.x;
                }
            }
            return std::nullopt;
        }

        size_t firstPageVertex{}, pageVertices{};
        uint32_t groundMesh = UINT32_MAX;
        bool isGround(uint32_t index) const
        {
            return index >= groundMesh && index - groundMesh <
                   HeightField::chunkCount * (pages.empty() ? 1 : pages.size());
        }

        std::array<uint32_t, 2> groveMaterials{UINT32_MAX, UINT32_MAX};

        bool bends(uint32_t material, uint32_t mesh) const
        {
            return material == uint32_t(wind.material) || mesh == grass.mesh ||
                   material == groveMaterials[0] || material == groveMaterials[1];
        }

        GrassPatch grass;
        std::vector<size_t> grassNodes;

        size_t instanceCount() const
        {
            return objects.size() - grassNodes.size() + grassNodes.size() * grass.count();
        }

        void appendInstances(std::vector<Transform>& list, size_t node, uint32_t meshIndex, uint32_t material) const
        {
            const auto root = instance(node, meshIndex, material);
            if (meshIndex == grass.mesh)
            {
                const auto parent = graph[node].parent;
                const auto page = std::ranges::find(pages, parent.value_or(SIZE_MAX), &GroundPage::node);
                grass.append(list, root, page == pages.end() ? grass.terrain.get() : page->field.get());
            }
            else
                list.push_back(root);
        }

        // A node may contain both the pot and the leaves. Only deform the selected primitive.
        Transform instance(size_t node, uint32_t meshIndex, uint32_t material) const
        {
            auto t = transforms[node];
            if (ranges[meshIndex].forest)
            {
                t.bend = vec4(0, 0, 2, 0); // Batched canopy vertices, no per-tree graph transforms.
                return t;
            }
            if (wind.active() && !isGround(meshIndex) && bends(material, meshIndex))
            {
                const auto& box = ranges[meshIndex].bounds;
                const float height = 2.f * box.extents.y;
                if (height > 1e-6f)
                {
                    const float scale = std::min(1.f, height * length(vec3(t.world[1])));
                    t.bend = vec4(windVector * scale, box.center.y - box.extents.y, 1.f / height);
                }
            }
            // A negative reciprocal tags patch-relative motion, even on a still day.
            if (meshIndex == grass.mesh)
            {
                t.bend.z = 0.f; // Grass roots are at zero. Scatter uses Z for previous elevation.
                t.bend.w = -.5f / ranges[meshIndex].bounds.extents.y;
            }
            return t;
        }

        // Match windPadding() in BistroGltfTransform.glsl for the CPU queue and local shadows.
        static Math::BoundingBox padded(Math::BoundingBox box, const Transform& t)
        {
            if (t.bend.w != 0.f)
                box.extents += .13f * length(vec2(t.bend)) *
                    vec3(length(vec3(t.normalX)), length(vec3(t.normalY)), length(t.normalZ));
            return box;
        }

        Eugenix::Scene::SceneGraph graph;
        std::vector<Object> objects;
        std::vector<SceneMaterial> materials;
        std::vector<Range> ranges;
        Mesh mesh;
        uint32_t vertexCount{}, indexCount{}, lodIndexCount{};

        struct ShadowTile
        {
            mat4 projection{1.f};
            VkRect2D rect{};
            std::array<uint32_t, 3> levels{};
            uint32_t triangles{};
            float limit{};
        };

        struct Stats
        {
            size_t changedNodes{};
            uint32_t visible{}, shadowCasters{}, shadowDraws{};
            uint32_t commands{}, triangles{};
            uint32_t localFaces{}, localDraws{};
            bool localReused{};
            uint32_t shadowTriangles{}, fading{};
            uint32_t staticCasters{}, dynamicCasters{};
            bool split{}, staticReused{};

            // Tile zero covers the entire scene. The two camera crops follow the fixed camera
            // command slots, then the optional static lists, one per tile.
            std::array<ShadowTile, 3> tiles{};
            uint32_t tileCount{1}, shadowMask{}, staticMask{};
            uint32_t viewCount() const { return (temporal ? 4u : hiZ ? 3u : 2u) + tileCount - 1; }
            uint32_t staticView() const { return split ? viewCount() : 0u; }
            uint32_t shadowView(uint32_t tile, bool stationary) const
            {
                if (stationary)
                    return staticView() + tile;
                return tile ? viewCount() - tileCount + tile : 0;
            }
            uint32_t shadowCapacity() const
            {
                const auto lists = std::popcount(shadowMask) + std::popcount(staticMask);
                return commands * std::max(1, lists);
            }
            float cameraTolerance{}, shadowLimit{};
            bool smoothLod{}, shadowReused{}, shadowFeedback{};
            std::array<uint32_t, 3> levels{}, shadowLevels{}, grassLevels{}, groundLevels{};
            std::array<std::array<uint32_t, 3>, 2> groveLevels{};

            void countGrove(const std::array<uint32_t, 2>& materials, uint32_t material, uint32_t level, uint32_t count)
            {
                for (size_t i = 0; i < materials.size(); ++i)
                    if (material == materials[i])
                        groveLevels[i][level] += count;
            }
            uint32_t groundTriangles{}, groundMorphs{};

            uint32_t cameraSlices() const { return cameraTolerance > 0 ? 3u : 1u; }
            uint32_t shadowSlices() const { return shadowLimit > 0 ? 3u : 1u; }
            uint32_t lodStride() const { return std::max(cameraSlices(), shadowSlices()); }
            uint32_t streamSlices() const
            {
                return tileCount * shadowSlices() + cameraSlices() + (temporal ? cameraSlices() + 1 : 0);
            }

            uint32_t cameraCommands{}, shadowCommands{};
            uint32_t depthInstances{}, occluded{};
            uint32_t early{}, late{}, lateCommands{};
            bool temporal{}, seeded{};
            bool indirect{}, feedback{}, bindless{}, hiZ{};
        } stats;

        // Owned by the sample's resize-dependent image pool.
        struct OcclusionTargets
        {
            Texture* depth{};
            Texture* pyramid{};
        } occlusion;

        struct LodTransitions
        {
            bool enabled{};
            float hysteresis = .10f;
            float durationMs = 150.f;
        } transitions;

        void resetHistory()
        {
            gpu.historyValid = gpu.lodValid = false;
            gpu.completed = {};
        }

        void resetOcclusionTargets()
        {
            occlusion = {};
            // The combined map shares the resize pool, but the original static map survives.
            compositeShadows = {};
            resetHistory();
        }

        bool gpuCulling{}, bindless{}, hiZ{}, temporalHiZ{};
        bool supportsHiZ() const { return gpu.depthPyramid && supportsBindless(); }
        bool supportsBindless() const { return gpu.materialTable != nullptr; }
        bool supportsGpuCulling() const { return gpu.maxGroups != 0; }

        // Appending objects is detected automatically. Invalidate after editing mesh/material links in place.
        void invalidateBatches()
        {
            gpu.objectCount = 0;
            ++staticRevision;
            invalidateShadowMap();
        }

        // The scene owns the contents of its shadow target. Invalidate after external writes
        // or in-place edits to geometry, alpha textures or material factors.
        bool cacheShadows{}, splitShadows{};
        void invalidateShadowMap()
        {
            cachedShadow = {};
            localMaps.ready = false;
        }

        // A dynamic root includes its descendants. The imported graph remains renderer-independent.
        void setDynamicCaster(size_t node, bool enabled)
        {
            if (node >= graph.size())
                return;
            dynamicRoots.resize(graph.size());
            dynamicRoots[node] = enabled;
        }

        Texture* combinedShadow() const { return compositeShadows[stats.tileCount > 1]; }

      private:
        friend class SceneRenderer;

        struct LocalMaps
        {
            // Allocate only the combinations selected in this scene. The active
            // atlas is shared by the opaque receiver, local fog and rain.
            std::array<Texture*, 3> targets{};
            Texture* atlas{};
            Buffer* stream{};
            std::array<vec4, 2 * maxLights> projections{};
            size_t objects{};
            uint32_t builds{};
            bool ready{}, staticOnly{};
        } localMaps;

        struct ShadowKey
        {
            VkImage image;
            mat4 lightVP;
            size_t objects;
            float lodLimit;
            bool indirect, bindless, split;

            bool operator==(const ShadowKey&) const = default;
        };
        std::array<std::optional<ShadowKey>, 3> cachedShadow{};
        // Retain at most one working image per mode across UI switches, until resize.
        std::array<Texture*, 2> compositeShadows{};
        std::vector<uint8_t> dynamicRoots, dynamicNodes;
        bool dynamicDirty{};
        Wind submittedWind{};
        GrassPatch submittedGrass{};
        bool submittedGroundLod{};
        vec2 windVector{};
        std::vector<uint8_t> foliageNodes;

        vec4 windTimes(float intensity = 0.f) const
        {
            return {wind.seconds, wind.sameField(submittedWind) ? submittedWind.seconds : wind.seconds,
                    0.f, intensity};
        }
        uint64_t staticRevision{}; // Independent of the shadow cache and camera visibility.

        // Shadow, camera LODs, optionally late LODs and the unculled source transforms.
        uint32_t streamTail() const
        {
            return stats.streamSlices() * uint32_t(gpu.candidateCount);
        }

        struct alignas(16) Batch
        {
            vec4 center;
            vec3 extents;
            uint32_t materialIndex;
            glm::uvec4 range, lodIndices;
            vec4 lodErrors;
        };
        static_assert(offsetof(Batch, materialIndex) == 28 && offsetof(Batch, lodIndices) == 48 &&
                      offsetof(Batch, lodErrors) == 64 && sizeof(Batch) == 80);
        static_assert(sizeof(VkDrawIndexedIndirectCommand) == 20);

        struct Indirect
        {
            struct Slot
            {
                bool ready{}, culling{}, bindless{}, hiZ{}, temporal{}, seeded{};
                uint32_t active{}, cameraSlices{}, shadowSlices{}, fadeBase{}, staticView{};
                uint32_t tileCount{}, shadowMask{}, staticMask{};
            };

            size_t objectCount{};
            Render::RenderQueueRuns submitted, ordered;
            uint32_t maxGroups{}, maxDraws{};
            VkDeviceSize maxStorageRange{};
            Buffer* history{}; // Persistent across frame slots, accessed only on the graphics queue.
            bool historyValid{};
            Buffer* lodHistory{}; // One source/target/phase record per original candidate.
            bool lodValid{};
            DynamicUniformSlice constants{};
            Buffer* groups{};
            Buffer* input{};
            Buffer* commands{};
            Buffer* materialTable{};
            Buffer* terrainPlanes{};
            bool depthPyramid{}, hasLods{};
            Buffer* filtered{};
            Buffer* compacted{};
            Buffer* counts{};
            // Regular instances are uploaded. Compute fills the remaining slots.
            size_t candidateCount{};
            uint32_t groundBatches{}, firstGrassBatch{};
            std::vector<size_t> groundNodes;
            std::vector<Object> candidates;
            std::vector<Batch> batches;
            std::vector<Object> transparent;
            std::array<Slot, Swapchain::MAX_FRAMES_IN_FLIGHT> completed{};
        } gpu;

        struct MirrorIndirect
        {
            struct Slot
            {
                uint32_t count{}, stride{};
                float pixels{};
            };
            Buffer *input{}, *visible{}, *commands{}, *compacted{}, *counts{};
            DynamicUniformSlice constants{};
            uint32_t stride{}, count{};
            std::array<Slot, Swapchain::MAX_FRAMES_IN_FLIGHT> completed{};
        } mirror, shore;

        // Shadow and camera lists, plus late lists and original candidates in temporal mode.
        // CPU-sorted transparent instances always follow the GPU slices.
        Buffer* stream{};
        std::vector<Transform> transforms;
        std::vector<uint64_t> revisions;
        std::vector<Transform> ordered;

        Status update()
        {
            EX_TRY(packLights());
            stats = {};
            stats.changedNodes = graph.update();
            transforms.resize(graph.size());
            revisions.resize(graph.size());
            ordered.clear();
            const bool partition = cacheShadows && splitShadows;
            if (wind.material < -1 || (wind.material >= 0 && size_t(wind.material) >= materials.size()) ||
                !(wind.strength >= 0.f && wind.strength <= 2.f && std::isfinite(wind.azimuth) &&
                  std::isfinite(wind.seconds)))
                return fail(ErrorKind::InvalidState, "Invalid foliage material or wind parameters");

            grassNodes.clear();
            if (grass.mesh != UINT32_MAX)
            {
                if (grass.mesh >= ranges.size() || grass.material >= materials.size() ||
                    grass.rows < 4 || grass.rows > (grass.terrain ? 128u : 32u) ||
                    grass.columns < 1 || grass.columns > 160 || !(grass.maxSlope >= 0.f && grass.maxSlope <= 80.f) ||
                    !(grass.height >= .25f && grass.height <= 2.f))
                    return fail(ErrorKind::InvalidState, "Invalid grass patch");
                for (const auto& object : objects)
                    if (object.mesh == grass.mesh)
                        grassNodes.push_back(object.node);
                if (grass != submittedGrass)
                    invalidateBatches();
            }

            if (wind.active())
            {
                const float angle = radians(wind.azimuth);
                windVector = wind.strength * vec2(std::cos(angle), std::sin(angle));
                foliageNodes.assign(graph.size(), 0);
                for (const auto& object : objects)
                    if (bends(object.material, object.mesh))
                        foliageNodes[object.node] = 1;
            }
            // A wind tick only dirties dynamic depth. The graph and static probe key stay stable.
            if ((wind.active() || submittedWind.active()) &&
                (!wind.sameField(submittedWind) || wind.seconds != submittedWind.seconds))
            {
                localMaps.ready = false;
                if (partition)
                    dynamicDirty = true;
                else
                    invalidateShadowMap();
            }
            const bool trackMotion = partition || wind.active() || !dynamicRoots.empty();
            if (trackMotion)
            {
                dynamicRoots.resize(graph.size());
                dynamicNodes.resize(graph.size());
            }
            for (size_t i = 0; i < graph.size(); ++i)
            {
                const auto& node = graph[i];
                bool moving = false;
                if (trackMotion)
                {
                    moving = dynamicRoots[i] || (wind.active() && foliageNodes[i]) ||
                             (node.parent && dynamicNodes[*node.parent]);
                    // A change in membership must remove the old silhouette from the static map.
                    if (bool(dynamicNodes[i]) != moving)
                    {
                        ++staticRevision;
                        invalidateShadowMap();
                    }
                    dynamicNodes[i] = moving;
                }
                if (revisions[i] == node.revision)
                    continue;

                // Hiding a subtree removes its old silhouette even though no transform is uploaded.
                if (moving)
                    ++dynamicRevision;
                else
                    ++staticRevision;
                localMaps.ready = false;
                if (partition && moving)
                    dynamicDirty = true;
                else
                    invalidateShadowMap();
                if (!node.worldVisible)
                {
                    revisions[i] = node.revision;
                    continue;
                }

                const auto linear = mat3(node.world);
                const auto det = determinant(linear);
                if (!std::isfinite(det) || det == 0.f)
                    return fail(ErrorKind::Asset, "Invalid instance transform: " + node.name);

                const auto normals = transpose(inverse(linear));
                for (int c = 0; c < 3; ++c)
                    if (!std::isfinite(node.world[3][c]) || any(isnan(normals[c])) || any(isinf(normals[c])))
                        return fail(ErrorKind::Asset, "Non-finite instance transform: " + node.name);

                revisions[i] = node.revision;
                // Sorting, LOD transitions and early/late compaction all preserve this word.
                const float id = float(i + 1);
                transforms[i] = {node.world, vec4(normals[0], det < 0.f ? -id : id),
                                 vec4(normals[1], 0), normals[2]};
            }

            if (partition)
            {
                for (const auto& object : objects)
                {
                    if (materials[object.material].transparent())
                        continue;
                    const auto count = object.mesh == grass.mesh ? grass.count() : 1u;
                    if (dynamicNodes[object.node])
                        stats.dynamicCasters += count;
                    else
                        stats.staticCasters += count;
                }
                stats.split = stats.staticCasters && stats.dynamicCasters;
                if (!stats.split && dynamicDirty)
                    invalidateShadowMap();
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
