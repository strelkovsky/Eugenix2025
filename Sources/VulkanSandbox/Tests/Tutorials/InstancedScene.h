#pragma once

#include "RasterLesson.h"
#include <optional>
#include "Render/Vulkan/RenderScene.h"
#include "Engine/Scene/SceneGraph.h"
#include "Engine/Render/RenderQueueStats.h"

namespace Eugenix::Vulkan::Tutorial
{
    struct InstancedScene
    {
        struct Range
        {
            uint32_t first, count;
            Math::BoundingBox bounds;
            Geometry::MeshLods lods{};
        };

        struct Object
        {
            size_t node;
            uint32_t mesh, material;
        };

        // std430, binding 2. Store the sign of the determinant in the unused column padding.
        struct alignas(16) Transform
        {
            mat4 world;
            vec4 normalX, normalY;
            vec3 normalZ;
            uint32_t materialIndex{};
        };
        static_assert(offsetof(Transform, materialIndex) == 108 && sizeof(Transform) == 112);

        Eugenix::Scene::SceneGraph graph;
        std::vector<Object> objects;
        std::vector<SceneMaterial> materials;
        std::vector<Range> ranges;
        Mesh mesh;
        uint32_t vertexCount{}, indexCount{}, lodIndexCount{};

        struct Stats
        {
            size_t changedNodes{};
            uint32_t visible{}, shadowCasters{}, shadowDraws{};
            uint32_t commands{}, triangles{};
            uint32_t shadowTriangles{}, fading{};
            float cameraTolerance{}, shadowLimit{};
            bool smoothLod{}, shadowReused{}, shadowFeedback{};
            std::array<uint32_t, 3> levels{}, shadowLevels{};

            uint32_t cameraSlices() const { return cameraTolerance > 0 ? 3u : 1u; }
            uint32_t shadowSlices() const { return shadowLimit > 0 ? 3u : 1u; }
            uint32_t lodStride() const { return std::max(cameraSlices(), shadowSlices()); }
            uint32_t streamSlices() const
            {
                return shadowSlices() + cameraSlices() + (temporal ? cameraSlices() + 1 : 0);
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
            invalidateShadowMap();
        }

        // The scene owns the contents of its shadow target. Invalidate after external writes
        // or in-place edits to geometry, alpha textures or material factors.
        bool cacheShadows{};
        void invalidateShadowMap() { cachedShadow.reset(); }

      private:
        friend class SceneRenderer;

        struct ShadowKey
        {
            VkImage image;
            mat4 lightVP;
            size_t objects;
            float lodLimit;
            bool indirect, bindless;

            bool operator==(const ShadowKey&) const = default;
        };
        std::optional<ShadowKey> cachedShadow;

        // Shadow, camera LODs, optionally late LODs and the unculled source transforms.
        uint32_t streamTail() const
        {
            return stats.streamSlices() * uint32_t(gpu.nodes.size());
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
                bool ready{}, culling{}, bindless{}, hiZ{}, temporal{}, seeded{}, shadowReused{};
                uint32_t active{}, cameraSlices{}, shadowSlices{}, fadeBase{};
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
            bool depthPyramid{}, hasLods{};
            Buffer* filtered{};
            Buffer* compacted{};
            Buffer* counts{};
            std::vector<uint32_t> nodes;
            std::vector<Batch> batches;
            std::vector<Object> transparent;
            std::array<Slot, Swapchain::MAX_FRAMES_IN_FLIGHT> completed{};
        } gpu;

        // Shadow and camera lists, plus late lists and original candidates in temporal mode.
        // CPU-sorted transparent instances always follow the GPU slices.
        Buffer* stream{};
        std::vector<Transform> transforms;
        std::vector<uint64_t> revisions;
        std::vector<Transform> ordered;

        Result<> update()
        {
            stats = {};
            stats.changedNodes = graph.update();
            transforms.resize(graph.size());
            revisions.resize(graph.size());
            ordered.clear();
            for (size_t i = 0; i < graph.size(); ++i)
            {
                const auto& node = graph[i];
                if (revisions[i] == node.revision)
                    continue;

                // Hiding a subtree removes its old silhouette even though no transform is uploaded.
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
                transforms[i] = {node.world, vec4(normals[0], det < 0.f ? -1.f : 1.f),
                                 vec4(normals[1], 0), normals[2]};
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
