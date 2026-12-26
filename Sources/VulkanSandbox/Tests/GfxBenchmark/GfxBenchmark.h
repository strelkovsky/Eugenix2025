#pragma once

#include "GeometryCache.h"
#include "FrameImageLayouts.h"
#include "Render/Vulkan/TransientImagePool.h"
#include "Render/Vulkan/TransientBufferCache.h"
#include "Render/Vulkan/GraphMemoryManager.h"
#include "RayScene.h"
#include "GpuProfiler.h"
#include "GraphMemoryPanel.h"
#include "Viewpoint.h"
#include "ColorGrading.h"
#include "DepthOfField.h"
#include "MotionBlur.h"
#include "DynamicResolution.h"
#include "ScreenSpaceGI.h"
#include "SSRCapture.h"
#include "SSRWeights.h"
#include "SSRStochasticWeights.h"
#include "CascadedShadows.h"
#include "LocalShadows.h"
#include "Weather.h"
#include "Engine/Math/Cubemap.h"
#include <bit>
#include <charconv>
#include <deque>
#include <chrono>
#include <cmath>
#include <limits>

namespace Eugenix::Vulkan::Tutorial
{
    class GfxBenchmark final : public RasterLesson
    {
      public:
        GfxBenchmark(const char* title, int frames) : RasterLesson(title, frames)
        {
            _reload.bistro = true;
            _byMaterial = Bistro::environment("EUGENIX_BISTRO_CULLING") == "material";
            _config.window = {title, 1920, 1080};
            _config.debug.showRenderStats = false;
            _config.vulkan.demoteToHelper = true;
            _stochasticSSR = Bistro::environment("EUGENIX_BISTRO_STOCHASTIC_SSR") == "on";
            if (_ssrMode.empty() && _stochasticSSR)
                _ssrMode = "neural";
            if (_ssrMode == "neural")
            {
                _config.vulkan.shaderFloat16 = true;
                _config.vulkan.fp16VectorWidth = 16;
                _config.vulkan.fp16VectorStage = VK_SHADER_STAGE_FRAGMENT_BIT;
                // Existing Bistro shaders use device-scope atomics alongside the NV shader.
                _config.vulkan.vectorDeviceScope = true;
            }
            if (_ssrCapture.enabled())
                _config.vulkan.features.fragmentStoresAndAtomics = VK_TRUE;
            _config.vulkan.descriptorHeap =
                Bistro::environment("EUGENIX_BISTRO_DESCRIPTOR_HEAP") == "on" &&
                Bistro::environment("EUGENIX_BISTRO_DESCRIPTOR_HEAP_EXTENSION") != "off";
            cacheHeapDescriptors = Bistro::environment("EUGENIX_BISTRO_HEAP_CACHE") != "off";
            preferLocalHeaps = Bistro::environment("EUGENIX_BISTRO_HEAP_MEMORY") == "local";
            _config.vulkan.rayQuery = Bistro::environment("EUGENIX_BISTRO_RAY_QUERY") != "off";
            _config.vulkan.clusterAcceleration =
                Bistro::environment("EUGENIX_BISTRO_CLAS_EXTENSION") != "off";
            _config.vulkan.opacityMicromap = Bistro::environment("EUGENIX_BISTRO_OMM_EXTENSION") != "off";
            _textureMode = Bistro::environment("EUGENIX_BISTRO_TEXTURES");
            if (_textureMode.empty())
                _textureMode = "rgba";
            _config.vulkan.optionalTextureCompressionBC = _textureMode != "rgba";
            const auto af = Bistro::environment("EUGENIX_BISTRO_ANISOTROPY");
            if (!af.empty())
            {
                const auto end = af.data() + af.size();
                const auto parsed = std::from_chars(af.data(), end, _requestedAF);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::has_single_bit(_requestedAF) ||
                    _requestedAF > 16)
                    _requestedAF = 0;
            }
            _config.vulkan.optionalSamplerAnisotropy = _requestedAF > 1;
            materialAnisotropy = float(_requestedAF);
            _config.vulkan.optionalMultiDrawIndirect = true;
            _config.vulkan.descriptorIndexing = true;
            _config.vulkan.meshShader = Bistro::environment("EUGENIX_BISTRO_MESH_SHADER") != "off";
            _config.vulkan.taskShader = Bistro::environment("EUGENIX_BISTRO_TASK_SHADER") != "off";
            _config.vulkan.meshShaderQueries = true;
            _config.vulkan.meshShaderNarrowStorage =
                Bistro::environment("EUGENIX_BISTRO_NARROW_STORAGE") != "off";
            _maxGpuCheckpoints = Bistro::PassTimings::checkpoints + 2; // Optional OMM bake, then AS build
            // OMM needs one tile dispatch per material and one bake per contiguous ray range.
            // Reserve all six material passes and the filtering dispatches per extra capture.
            maxDraws = 1200 + 2 * 132 + localProbeCount * (6 * 132 + specularLevels) +
                       (_config.vulkan.opacityMicromap ? 2 * 256 : 0);
            // All static shadow faces can be built in the same frame as the probes.
            if (Bistro::environment("EUGENIX_BISTRO_LOCAL_SHADOWS") != "off")
                maxDraws += 132 * localFaces;
            maxDraws += 132; // Optional rain shelter projection.
            maxDraws += 132; // At most one height bake per material during warmup.
            uniformBytesPerDraw = sizeof(Params);
        }

      private:
        using Shading = Bistro::Shading;
        using LocalShadows = Bistro::LocalShadows;
        static constexpr uint32_t localFaces = LocalShadows::rows * LocalShadows::columns;

        struct alignas(16) ReflectionProbe
        {
            vec4 center, lower, upper;
        };

        // Street-space X and Z follow the two facades. Center W controls the horizontal fade.
        static constexpr uint32_t localProbeCount = 2;
        static inline const std::array<ReflectionProbe, localProbeCount> localProbes = {{
            {{-10.5f, 2.8f, -7.f, 4.f}, {-21.f, -.15f, -26.f, 0.f}, {-1.4f, 16.f, 6.8f, 0.f}},
            {{5.5f, 2.9f, 10.4f, 4.f}, {-10.f, -.15f, -1.7f, 0.f}, {23.f, 16.f, 20.5f, 0.f}},
        }};
        static constexpr uint32_t specularLevels = 7;
        static constexpr const char* aoModes[] = {"ssao", "gtao", "temporal"};
        static constexpr const char* probeModes[] = {"global", "local", "corrected"};

        struct alignas(16) Params
        {
            mat4 vp, inverseVP, lightVP;
            vec3 eye;
            float specularAA;
            vec4 sun, settings, material, positionStep;
            vec4 probeFrame;
            std::array<ReflectionProbe, localProbeCount> probes;
            vec4 shadowFilter;
            Bistro::CascadedShadows::Tiles cascades;
            std::array<vec4, LocalShadows::rows> lamps;
            vec4 localShadow;
            mat4 rainVP;
            vec4 weather, clouds, wind, shafts;
        };
        static_assert(offsetof(Params, specularAA) == 204 && sizeof(Params) == 768);
        static constexpr uint32_t shadowSize = Bistro::CascadedShadows::size;
        static constexpr float shadowWidth = Bistro::CascadedShadows::width, shadowNear = .1f, shadowFar = 230.f;
        static constexpr float maxPenumbra = 16.f; // Texels, inside the shadow map's edge fade.
        static constexpr float verticalFov = 60.f;
        static constexpr float cameraNear = .12f, cameraFar = 210.f;
        static constexpr float minLodPixels = .125f;
        static constexpr float maxLodPixels = 512.f;

        // Zero disables camera LOD on both draw paths without losing the selected budget.
        float cameraPixelBudget() const
        {
            return _autoLod ? _lodPixels : 0.f;
        }

        float lodDistance(const Bistro::Part& part, vec3 eye) const
        {
            if (_sphereLod)
            {
                const auto& sphere = part.sphere;
                return std::max(glm::length(eye - sphere.center) - sphere.radius, 0.f);
            }
            const auto& box = part.bounds;
            return glm::length(glm::max(glm::abs(eye - box.center) - box.extents, vec3(0)));
        }

        const char* lodBoundsName() const
        {
            return _sphereLod ? "sphere" : "aabb";
        }

        int activeFrustumBounds() const
        {
            // The CPU queue and a frozen inspector use the captured six planes, not the live VP.
            const bool frozen = _queueDebug.enabled && _queueDebug.freeze;
            if (_frustumBounds == 2 && (_submission == Submission::Direct || frozen))
                return 1;
            return _frustumBounds;
        }

        const char* frustumBoundsName() const
        {
            return frustumBoundsNames[activeFrustumBounds()];
        }

        bool useWind() const
        {
            return _pbr && _weather.wind;
        }

        float windMargin() const
        {
            // Conservative displacement bound from BistroWind.glsl, in metres.
            return useWind() ? .13f * _weather.amplitude() : 0.f;
        }

        Math::BoundingBox sweptBox(const Bistro::Part& part) const
        {
            auto box = part.bounds;
            if (_materials[part.material].foliage)
                box.extents += vec3(windMargin());
            return box;
        }

        // Preserve the queue sort origin when only the visibility test changes.
        void withFrustumBounds(const Bistro::Part& part, const auto& visit) const
        {
            if (_frustumBounds != 0)
            {
                auto sphere = part.sphere;
                if (_materials[part.material].foliage)
                    sphere.radius += windMargin();
                visit(sphere);
            }
            else
                visit(sweptBox(part));
        }

        struct Shot
        {
            vec3 from, to, focus;
        };

        static constexpr Shot shots[] = {{{-16, 2.45, 7.35}, {-12, 2.45, 4}, {0, 4.6, 0}},
                                         {{5, 3, 15}, {.5, 2.5, 12.4}, {-5, 3.8, -4}},
                                         {{-14, 2.6, -12}, {-11, 2, -9}, {-3, 4, 2}},
                                         {{-9, 3.6, 12}, {-8.5, 2, 6}, {-4, 3.4, -5}}};

        template <class T>
        Result<Buffer*> geometryBuffer(const std::vector<T>& data, VkBufferUsageFlags usage)
        {
            auto& target = buffers.emplace_back();
            EX_TRY(target.init(_device, _deviceMemoryProperties, sizeof(T) * data.size(),
                               VK_BUFFER_USAGE_TRANSFER_DST_BIT | usage | addressUsage(), nullptr,
                               BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(_device, target.handle(), &requirements);
            _profiler.memory.geometry += requirements.size;
            EX_TRY(queueGeometry(target, data.data()));
            return &target;
        }

        using Submission = Bistro::Submission;

        Result<Buffer*> commandBuffer(size_t slots, bool readback = false)
        {
            auto& target = buffers.emplace_back();
            EX_TRY(target.init(_device, _deviceMemoryProperties, slots * sizeof(VkDrawIndexedIndirectCommand),
                               VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                   addressUsage() |
                                   (readback ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : 0),
                               nullptr, BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(_device, target.handle(), &requirements);
            _profiler.memory.geometry += requirements.size;
            return &target;
        }

        Result<> prepareTextureTable()
        {
            constexpr uint32_t capacity = 512; // Bistro.frag
            if (!heaps && !TextureTable::supported(_physicalDevice, capacity))
                return {};

            std::vector<Texture*> textures;
            std::vector<Bistro::GpuMaterial> materials;
            const auto append = [&](Texture* texture)
            {
                textures.push_back(texture);
                return uint32_t(textures.size() - 1);
            };

            // gl_InstanceIndex names the dense group, not the source glTF material number.
            for (const auto& group : _groups)
            {
                const auto& m = _materials[group.material];
                const uint32_t albedo = append(m.albedo);
                const uint32_t normal = append(m.normal);
                const uint32_t properties = m.properties ? append(m.properties) : normal;
                const uint32_t detail = m.depthMap ? append(m.depthMap) : m.emission ? append(m.emission) : albedo;
                materials.push_back({{albedo, normal, properties, detail}, Bistro::materialFlags(m)});
            }
            if (textures.size() > capacity)
                return {};

            EX_ASSIGN(_gpuMaterials, geometryBuffer(materials, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            if (heaps)
            {
                EX_TRY(heaps->table(textures));
                textureTable.size = uint32_t(textures.size());
            }
            else
                EX_TRY(textureTable.init(_device, Renderer::bindings, {VK_SHADER_STAGE_ALL, 0, sizeof(Push)},
                                         materialSampler(), textures, capacity));
            _bindless.program.usesTextureTable = true;
            _depthOnly.program.usesTextureTable = true;
            std::printf("Bistro texture table | %u / %u maps | %zu materials\n", textureTable.size, capacity,
                        materials.size());
            return {};
        }

        static Result<uint32_t> groupSize(const char* key)
        {
            const auto value = Bistro::environment(key);
            if (value.empty() || value == "32")
                return 32u;
            if (value == "64")
                return 64u;
            return fail(ErrorKind::Initialization, std::string(key) + " must be 32 or 64");
        }

        const char* taskCompaction() const
        {
            if (!_testCones)
                return "direct";
            return _atomicTask ? "atomic" : "mask";
        }

        static uint32_t taskEntryWords(bool packed) { return packed ? 1u : 2u; }
        uint32_t taskPayloadBytes() const
        {
            return _taskGroupSize * taskEntryWords(_packedPayload) * sizeof(uint32_t);
        }

        void selectTaskShader()
        {
            std::string name = "Bistro";
            if (!_testCones || _atomicTask)
                name += std::string("_") + taskCompaction();
            _taskSurface.program.task = name + ".task";
            _taskSurface.program.taskEntryWords = taskEntryWords(_packedPayload);
        }

        bool canFetchNative() const
        {
            return _packMeshlets && _config.vulkan.meshShaderNarrowStorage;
        }

        void selectTriangleShaders()
        {
            std::string suffix = _packing == "off" ? "" : "_" + _packing;
            if (_nativeFetch)
                suffix += "_native";
            if (_triangleMode != 0)
                suffix += _triangleMode == 1 ? "_on" : "_stats";
            if (_maxTriangles == Bistro::MeshletBuilder::niagaraTriangles)
                suffix += "_96";
            _meshSurface.program.vertex = "Bistro" + suffix + ".mesh";
            _taskSurface.program.vertex = "BistroTask" + suffix + ".mesh";
        }

        Result<> prepareMeshShader(const Bistro::MeshletData& data, const VkPhysicalDeviceLimits& limits)
        {
            if (!_config.vulkan.meshShader ||
                data.words.size() > limits.maxStorageBufferRange / sizeof(uint32_t) ||
                _city.streams[0]->size() > limits.maxStorageBufferRange)
                return {};

            VkPhysicalDeviceMeshShaderPropertiesEXT mesh{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &mesh;
            vkGetPhysicalDeviceProperties2(_physicalDevice, &props);

            const auto meshLimit = std::min(mesh.maxMeshWorkGroupInvocations, mesh.maxMeshWorkGroupSize[0]);
            if (_meshGroupSize == 64 && meshLimit < 64)
            {
                std::puts("Bistro mesh group size 64 unavailable, trying 32");
                _meshGroupSize = 32;
            }

            // ImGui can enable triangle culling on either path. Match projected and clipFlags in Bistro.mesh.
            constexpr auto triangleScratch = Bistro::MeshletData::maxVertices * (2 * sizeof(float) + sizeof(uint32_t));

            // Match the row split in BistroGather.comp, including possible padding on the final row.
            const auto count = data.clusters.size();
            const auto rows = (count + 65534) / 65535;
            if (mesh.maxMeshWorkGroupCount[0] < std::min<size_t>(count, 65535) ||
                mesh.maxMeshWorkGroupCount[1] < rows || mesh.maxMeshWorkGroupTotalCount < count + rows - 1 ||
                meshLimit < _meshGroupSize ||
                mesh.maxMeshSharedMemorySize < triangleScratch ||
                mesh.maxMeshOutputVertices < data.maxVertices ||
                mesh.maxMeshOutputPrimitives < _maxTriangles)
                return {};

            _drawMesh = reinterpret_cast<PFN_vkCmdDrawMeshTasksIndirectEXT>(
                vkGetDeviceProcAddr(_device, "vkCmdDrawMeshTasksIndirectEXT"));
            if (!_drawMesh)
                return {};

            if (_config.vulkan.meshShaderQueries)
                _meshQueries.init(_device, frameCount());
            EX_ASSIGN(_meshData, geometryBuffer(data.words, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            _coneCount = data.coneCount;
            if (_config.vulkan.taskShader)
                std::printf("Bistro cone format %s | %u bytes/cone | %llu bytes saved | bounds %s\n",
                            coneFormatName(), coneBytes(), coneSavings(), coneBoundsName());
            _meshletSavings = (data.unpackedWords - data.words.size()) * sizeof(uint32_t);
            std::printf("Bistro meshlet packing %s | %u / %zu short refs | %.2f -> %.2f MiB\n",
                        _packMeshlets ? "on" : "off", data.shortCount, count,
                        Bistro::VideoMemory::mib(data.unpackedWords * sizeof(uint32_t)),
                        Bistro::VideoMemory::mib(_meshData->size()));
            // The diagnostic shader writes SSBO counters. The task path enables vertexPipelineStoresAndAtomics.
            _canCountTriangles = _config.vulkan.taskShader;
            if (_triangleMode == 2 && !_canCountTriangles)
            {
                std::puts("Bistro triangle counters unavailable, using on");
                _triangleMode = 1;
            }
            _pixelPad = std::ldexp(1.f, -int(limits.subPixelPrecisionBits));
            _meshSurface.program.usesTextureTable = true;
            _meshSurface.program.meshShader = true;

            const bool fits = Bistro::canPackTaskPayload(data.words.size(), _groups.size());
            if (_packedPayload && !fits)
            {
                std::puts("Bistro packed task payload exceeds 24-bit offsets or 8-bit groups, using wide");
                _packedPayload = false;
            }
            const auto supportsTask = [&](uint32_t lanes, bool packed)
            {
                const auto tasks = (count + lanes - 1) / lanes;
                const auto taskRows = (tasks + 65534) / 65535;
                const auto payload = lanes * taskEntryWords(packed) * sizeof(uint32_t);
                // ImGui can switch paths. The mask variant needs the most shared memory.
                const auto masks = (lanes / 32) * sizeof(uint32_t);
                return mesh.maxTaskWorkGroupInvocations >= lanes && mesh.maxTaskWorkGroupSize[0] >= lanes &&
                       mesh.maxTaskPayloadSize >= payload && mesh.maxTaskSharedMemorySize >= masks &&
                       mesh.maxTaskPayloadAndSharedMemorySize >= payload + masks &&
                       mesh.maxMeshPayloadAndSharedMemorySize >= payload + triangleScratch &&
                       mesh.maxTaskWorkGroupCount[0] >= std::min<size_t>(tasks, 65535) &&
                       mesh.maxTaskWorkGroupCount[1] >= taskRows &&
                       mesh.maxTaskWorkGroupTotalCount >= tasks + taskRows - 1 &&
                       mesh.maxMeshWorkGroupCount[0] >= lanes && mesh.maxMeshWorkGroupTotalCount >= lanes;
            };
            if (_config.vulkan.taskShader && _taskGroupSize == 64 && !supportsTask(64, _packedPayload))
            {
                std::puts("Bistro task group size 64 unavailable, trying 32");
                _taskGroupSize = 32;
            }
            _canTask = _config.vulkan.taskShader && supportsTask(_taskGroupSize, _packedPayload);
            _canSwitchPayload = _canTask && fits && supportsTask(_taskGroupSize, false);
            if (_nativeFetch && !canFetchNative())
            {
                std::puts(_packMeshlets ? "Bistro native meshlet fetch unavailable, using words"
                                        : "Bistro native meshlet fetch requires packed meshlets, using words");
                _nativeFetch = false;
            }
            _meshSurface.program.meshGroupSize = _meshGroupSize;
            selectTriangleShaders();
            if (_canTask)
            {
                _taskSurface.program.usesTextureTable = true;
                _taskSurface.program.meshShader = true;
                _taskSurface.program.meshGroupSize = _meshGroupSize;
                _taskSurface.program.taskGroupSize = _taskGroupSize;
                selectTaskShader();
                std::printf("Bistro task shader | %u lanes | %u material cones | %u experimental cones\n",
                            _taskGroupSize, data.singleSidedCones, data.coneCount);
            }
            std::printf("Bistro mesh shader | VK_EXT_mesh_shader | %u lanes | %.2f MiB geometry\n",
                        _meshGroupSize, Bistro::VideoMemory::mib(_meshData->size()));
            std::printf("Bistro preferred group size | mesh %u | task %u\n",
                        mesh.maxPreferredMeshWorkGroupInvocations, mesh.maxPreferredTaskWorkGroupInvocations);
            return {};
        }

        Result<> prepareMeshlets(const Bistro::MeshletData& data, const VkPhysicalDeviceLimits& limits)
        {
            const size_t count = data.clusters.size();
            if (!count || count > _maxIndirectCount || data.batchCount > limits.maxComputeWorkGroupCount[0] ||
                count > limits.maxStorageBufferRange / sizeof(Bistro::Meshlet) ||
                data.groups.size() > limits.maxStorageBufferRange / sizeof(Bistro::CullGroup))
                return {};

            EX_TRY(prepareMeshShader(data, limits));
            EX_ASSIGN(_meshletGroups, geometryBuffer(data.groups, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            EX_ASSIGN(_meshlets, geometryBuffer(data.clusters, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            _meshletCount = uint32_t(count);
            for (const auto& batch : std::span(data.groups).first(data.batchCount))
                _batchMaterials.push_back(batch.range.z);
            std::printf("Bistro meshlets | %u / %u / %u by LOD | %u batches | %u vertices / %u triangles max\n",
                        data.levels[0], data.levels[1], data.levels[2], data.batchCount,
                        data.maxVertices, _maxTriangles);
            return {};
        }

        Result<> prepareIndirect(const Bistro::MeshletData& meshlets)
        {
            const auto pyramid = Bistro::environment("EUGENIX_BISTRO_PYRAMID");
            if (!pyramid.empty() && pyramid != "mips" && pyramid != "spd")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_PYRAMID must be mips or spd");
            _requestSpd = pyramid == "spd";

            const auto mip = Bistro::environment("EUGENIX_BISTRO_HIZ_MIP");
            if (!mip.empty() && mip != "legacy" && mip != "coarse" && mip != "adaptive")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_HIZ_MIP must be legacy, coarse or adaptive");
            _hizMode = mip == "adaptive" ? 2 : mip == "coarse" ? 1 : 0;

            const auto queries = Bistro::environment("EUGENIX_BISTRO_MESH_QUERIES");
            if (!queries.empty() && queries != "off" && queries != "on")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESH_QUERIES must be off or on");
            _meshQueries.enabled = queries == "on";
            if (_meshQueries.enabled && !_config.vulkan.meshShaderQueries)
                std::puts("Bistro mesh queries unavailable, using visibility counters");

            const auto triangles = Bistro::environment("EUGENIX_BISTRO_TRIANGLES");
            if (!triangles.empty() && triangles != "off" && triangles != "on" && triangles != "stats")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_TRIANGLES must be off, on or stats");
            _triangleMode = triangles == "stats" ? 2 : triangles == "on" ? 1 : 0;

            const auto view = Bistro::environment("EUGENIX_BISTRO_MESHLET_VIEW");
            if (!view.empty())
            {
                const auto it = std::ranges::find(meshletViews, view);
                if (it == std::end(meshletViews))
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHLET_VIEW must be off, id, lod or fill");
                _meshletView = int(it - std::begin(meshletViews));
            }

            const auto payload = Bistro::environment("EUGENIX_BISTRO_TASK_PAYLOAD");
            if (!payload.empty() && payload != "wide" && payload != "packed")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_TASK_PAYLOAD must be wide or packed");
            _packedPayload = payload == "packed";

            const auto fetch = Bistro::environment("EUGENIX_BISTRO_MESHLET_FETCH");
            if (!fetch.empty() && fetch != "words" && fetch != "native")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHLET_FETCH must be words or native");
            _nativeFetch = fetch == "native";

            const auto compaction = Bistro::environment("EUGENIX_BISTRO_TASK_COMPACTION");
            if (!compaction.empty() && compaction != "mask" && compaction != "atomic")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_TASK_COMPACTION must be mask or atomic");
            _atomicTask = compaction == "atomic";

            const auto cones = Bistro::environment("EUGENIX_BISTRO_CONES");
            if (!cones.empty() && cones != "materials" && cones != "off" && cones != "single" &&
                cones != "reference")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_CONES must be materials, off, single or reference");
            _testCones = cones != "off" && cones != "reference";
            _forceSingle = cones == "single" || cones == "reference";

            const auto mode = Bistro::environment("EUGENIX_BISTRO_SUBMISSION");
            if (!mode.empty() && mode != "direct" && mode != "mdi" && mode != "compact" &&
                mode != "bindless" && mode != "hiz" && mode != "temporal" && mode != "meshlets" &&
                mode != "meshshader" && mode != "taskshader")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_SUBMISSION must be direct, mdi, compact, bindless, hiz, "
                            "temporal, meshlets, meshshader or taskshader");

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            _maxIndirectCount = props.limits.maxDrawIndirectCount;
            if (props.limits.maxImageDimension2D < shadowSize + Bistro::CascadedShadows::tileSize)
            {
                _csm.enabled = false;
                std::puts("Bistro CSM atlas unavailable, using single shadow map");
            }
            uint32_t count{};
            vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &count, families.data());
            // Direct draws can still use compute lighting without multiDrawIndirect or bindless textures.
            const bool compute = (families[*_queueFamilyIndices.graphics].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
            if (compute)
            {
                const auto& limits = props.limits;
                _maxLightGroup = limits.maxComputeWorkGroupInvocations >= 256 &&
                                 limits.maxComputeWorkGroupSize[0] >= 16 &&
                                 limits.maxComputeWorkGroupSize[1] >= 16 ? 16u : 8u;
            }
            _canTrace = compute && _config.vulkan.rayQuery && _config.vulkan.descriptorIndexing &&
                        Bistro::RayScene::supported(_physicalDevice, _groups, _rayLod, *_city.streams[0],
                                                    *_city.indices, _city.layout.strides[0], props.limits,
                                                    heaps != nullptr);
            _canClas = _canTrace && _config.vulkan.clusterAcceleration;
            // The sun, all cube faces, camera and post-processing share a frame's descriptor budget.
            const size_t materialPasses = 2 + 6 * (1 + localProbeCount) + (_local.enabled ? localFaces : 0);
            const auto bakeDraws = _groups.size() + _rayLod.ranges.size() + _heightCount;
            _canOmm = _canTrace && _config.vulkan.opacityMicromap &&
                      materialPasses * _groups.size() + 256 + bakeDraws <= maxDraws;
            if (_omm && !_canOmm)
            {
                _omm = false;
                std::puts("Bistro OMM unavailable, using standard shadows");
            }
            if (_rayEnabled && !_canTrace)
            {
                _rayEnabled = false;
                _pcss = false;
                std::puts("Bistro ray queries unavailable, using PCF");
            }
            if (_rayEnabled && !usesGBuffer())
                _shading = Shading::Deferred;
            if (Bistro::lightingGroup(_shading) > _maxLightGroup)
            {
                _shading = compute ? Shading::Compute : Shading::Deferred;
                std::printf("Bistro compute lighting unavailable at requested size, using %s\n",
                            Bistro::shadingName(_shading));
            }
            // SSR can use the depth hierarchy even with direct draw submission.
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(_physicalDevice, VK_FORMAT_R32_SFLOAT, &format);
            constexpr auto required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
            _canDepthPyramid = compute && (format.optimalTilingFeatures & required) == required;
            if (_ssr && !_canDepthPyramid)
                std::puts("Bistro SSR unavailable, using environment lighting");

            if (!_config.vulkan.features.multiDrawIndirect || !compute ||
                _groups.size() > props.limits.maxComputeWorkGroupCount[0] ||
                _primitives.size() > props.limits.maxStorageBufferRange / sizeof(Bistro::CullPrimitive))
            {
                std::puts("Bistro GPU indirect unavailable, using direct submission");
                return {};
            }

            // Each compact material uses one count. Larger ranges still work via split fixed MDI.
            _canCompact = _config.vulkan.drawIndirectCount &&
                          std::ranges::all_of(_groups, [this](const auto& group)
                                              { return group.primitiveCount <= _maxIndirectCount; });
            if (_canCompact && _config.vulkan.descriptorIndexing &&
                _config.vulkan.features.drawIndirectFirstInstance && _primitives.size() <= _maxIndirectCount)
                EX_TRY(prepareTextureTable());

            _canHiZ = textureTable.size && _canDepthPyramid;

            const auto& limits = props.limits;
            if (_canHiZ && limits.maxComputeWorkGroupInvocations >= 256 &&
                limits.maxComputeWorkGroupSize[0] >= 16 && limits.maxComputeWorkGroupSize[1] >= 16 &&
                limits.maxComputeSharedMemorySize >= 2048)
            {
                // One completion counter and one maximum per tile. The last workgroup resets the counter.
                const std::vector<uint32_t> zeros(1 + 64 * 64, 0);
                EX_ASSIGN(_spdScratch, geometryBuffer(zeros, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            }

            if (_canHiZ)
                EX_TRY(prepareMeshlets(meshlets, limits));

            const bool wantsMesh = mode == "meshshader" || mode == "taskshader";
            const bool wantsClusters = mode == "meshlets" || wantsMesh;
            const bool wantsPyramid = mode == "hiz" || mode == "temporal" || wantsClusters;
            if (mode == "taskshader" && _canTask)
                _submission = Submission::TaskShader;
            else if (wantsMesh && _drawMesh)
            {
                _submission = Submission::MeshShader;
                if (mode == "taskshader")
                    std::puts("Bistro taskshader unavailable, using meshshader");
            }
            else if (wantsClusters && _meshlets)
            {
                _submission = Submission::Meshlets;
                if (wantsMesh)
                    std::printf("Bistro %s unavailable, using meshlets\n", mode.c_str());
            }
            else if (wantsPyramid && _canHiZ)
            {
                _submission = mode == "hiz" ? Submission::HiZ : Submission::Temporal;
                if (wantsClusters)
                    std::printf("Bistro %s unavailable, using temporal\n", mode.c_str());
            }
            else if ((mode == "bindless" || wantsPyramid) && textureTable.size)
            {
                _submission = Submission::Bindless;
                if (wantsPyramid)
                    std::printf("Bistro %s unavailable, using bindless\n", mode.c_str());
            }
            else if (wantsPyramid || mode == "bindless" || mode == "compact" || mode == "mdi")
            {
                _submission = mode != "mdi" && _canCompact ? Submission::Compact : Submission::Mdi;
                if (mode != Bistro::submissionName(_submission))
                    std::printf("Bistro %s unavailable, using %s\n", mode.c_str(),
                                Bistro::submissionName(_submission));
            }

            // The first uint of each extra command-sized slot stores the GPU count for one material.
            const size_t capacity = std::max(_primitives.size(), size_t(_meshletCount));
            const size_t batches = std::max(_groups.size(), _batchMaterials.size());
            const size_t slots = capacity + (_canCompact ? batches : 0);
            std::vector<Bistro::CullGroup> groups;
            for (const auto& group : _groups)
                groups.push_back({{group.bounds.center, 0},
                                  {group.bounds.extents, float(_materials[group.material].foliage)},
                                  {group.primitiveStart, group.primitiveCount, uint32_t(groups.size()), 0},
                                  {group.sphere.center, group.sphere.radius}});
            std::vector<Bistro::CullPrimitive> primitives;
            primitives.reserve(_primitives.size());
            for (const auto& part : _primitives)
                primitives.push_back(Bistro::describePrimitive(part));
            EX_ASSIGN(_gpuGroups, geometryBuffer(groups, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
            EX_ASSIGN(_gpuPrimitives, geometryBuffer(primitives, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));

            const auto beforeCommands = _profiler.memory.geometry;
            _indirectFrames.resize(frameCount());
            if (_poolCommands)
                _commandPools.resize(frameCount());
            for (auto& slot : _indirectFrames)
            {
                if (!_poolCommands)
                    EX_ASSIGN(slot.commands, commandBuffer(slots));
                // Mesh streams reserve the indirect header and two sets of pass counters before visible[].
                constexpr size_t prefix = sizeof(uvec4) + sizeof(Bistro::MeshCounters);
                constexpr size_t stride = sizeof(VkDrawIndexedIndirectCommand);
                const bool readback = _canTask || _canCountTriangles;
                if (!_poolCommands && textureTable.size)
                {
                    constexpr size_t meshSlots = (prefix + stride - 1) / stride;
                    EX_ASSIGN(slot.gathered, commandBuffer(capacity + (_drawMesh ? meshSlots : 1), readback));
                }
                if (readback)
                {
                    auto& counters = buffers.emplace_back();
                    EX_TRY(counters.init(_device, _deviceMemoryProperties, sizeof(Bistro::MeshCounters),
                                         VK_BUFFER_USAGE_TRANSFER_DST_BIT));
                    slot.meshCounters = &counters;
                    EX_ASSIGN(slot.meshResults, counters.mapped<Bistro::MeshCounters>());
                }
                if (_canHiZ)
                {
                    if (!_poolCommands)
                        EX_ASSIGN(slot.occluders, commandBuffer(_primitives.size()));
                    EX_ASSIGN(slot.earlyCounters, storage(batches * sizeof(Bistro::GroupSummary)));
                    EX_ASSIGN(slot.earlyResults, slot.earlyCounters->mapped<Bistro::GroupSummary>());
                }
                EX_ASSIGN(slot.counters, storage(batches * sizeof(Bistro::GroupSummary)));
                EX_ASSIGN(slot.results, slot.counters->mapped<Bistro::GroupSummary>());
            }
            if (!_poolCommands)
                std::printf("Bistro command buffers | frameSlots=%u bytesPerSlot=%llu\n", frameCount(),
                            (_profiler.memory.geometry - beforeCommands) / frameCount());
            return {};
        }

        Result<> prepareGeometry(const Bistro::CookedScene& cooked)
        {
            const auto& model = cooked.model;
            const bool compress = !cooked.packed.empty();
            using V = Assets::MeshVertex;
            static_assert(sizeof(V) == 32 && offsetof(V, position) == 0 && offsetof(V, normal) == 12 &&
                          offsetof(V, uv) == 24);
            VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            if (_config.vulkan.meshShader)
                usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

            VkBufferUsageFlags indexUsage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            if (_config.vulkan.rayQuery)
            {
                usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
                if (!compress)
                    usage |= Bistro::RayScene::input;
                indexUsage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | Bistro::RayScene::input;
            }

            Buffer* vb{};
            if (compress)
            {
                _positionStep = cooked.positionStep;
                std::printf("Bistro maximum position error | %.8f scene units\n", cooked.maxError);
                EX_ASSIGN(vb, geometryBuffer(cooked.packed, usage));
                EX_TRY(_city.vertices(0, vb, sizeof(glm::uvec4)));
                _city.attribute(0, VK_FORMAT_R32G32B32A32_UINT, 0);
                _sunPass.program.vertex = "BistroShadow_vertices.vert";
                _capture.program.vertex = _surface.program.vertex = "Bistro_vertices.vert";
                _depthOnly.program.vertex = _bindless.program.vertex = "BistroBindless_vertices.vert";
            }
            else
            {
                EX_ASSIGN(vb, geometryBuffer(model.vertices, usage));
                EX_TRY(_city.vertices(0, vb, sizeof(V)));
                _city.attribute(0, 3, offsetof(V, position));
                _city.attribute(1, 3, offsetof(V, normal));
                _city.attribute(2, 2, offsetof(V, uv));
            }
            const auto original = (compress ? cooked.packed.size() : model.vertices.size()) * sizeof(V);
            _vertexSavings = original - vb->size();
            std::printf("Bistro packing %s | %u bytes/vertex | %.2f -> %.2f MiB\n", _packing.c_str(),
                        _city.layout.strides[0], Bistro::VideoMemory::mib(original),
                        Bistro::VideoMemory::mib(vb->size()));
            EX_ASSIGN(_city.indices, geometryBuffer(model.indices, indexUsage));
            return {};
        }

        Result<> prepareTextures(std::span<const Bistro::Map> maps, const fs::path& directory)
        {
            using namespace std::chrono;
            const auto start = steady_clock::now();
            Bistro::TextureCache cache;
            cache.scene = directory;
            cache.bc5 = _textureMode == "bc5" || _textureMode == "full";
            cache.bc7 = _textureMode == "bc7" || _textureMode == "full";
            if (!cache.bc5 && !cache.bc7 && _textureMode != "rgba")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_TEXTURES must be rgba, bc5, bc7 or full");
            if (cache.bc5 || cache.bc7)
            {
                cache.setup(_physicalDevice, _config.vulkan.features.textureCompressionBC);
                if (cache.supported.size() < 3)
                    std::printf("Bistro BC support incomplete | %zu/3 formats\n", cache.supported.size());
            }

            EX_TRY(Bistro::loadMaps(
                maps, cache,
                [this](const Bistro::MapImage& image, const fs::path& path)
                {
                    if (image.fallback && _fallbackCount++ == 0)
                        std::printf("Bistro first RGBA fallback | %s\n", path.string().c_str());
                    if (isBC5OrBC7(image.format))
                    {
                        if (image.format == VK_FORMAT_BC5_UNORM_BLOCK)
                            ++_bc5;
                        else if (image.format == VK_FORMAT_BC7_SRGB_BLOCK)
                            ++_bc7Srgb;
                        else
                            ++_bc7Linear;
                        const auto& dds = image.dds;
                        return pixels(dds.extent.width, dds.extent.height, image.format, dds.blocks.data(),
                                      dds.blocks.size(), true);
                    }
                    ++_rgba;
                    const auto& src = image.rgba;
                    return pixels(src.width, src.height, image.format, src.pixels.get(), src.size(), true);
                }));
            const double ms = duration<double, std::milli>(steady_clock::now() - start).count();
            std::printf("Bistro textures %s | %u BC7 sRGB | %u BC7 linear | %u BC5 | %u RGBA | %u fallback | "
                        "%.1f ms\n",
                        _textureMode.c_str(), _bc7Srgb, _bc7Linear, _bc5, _rgba, _fallbackCount, ms);
            return {};
        }

        Result<> prepareHeightMaps(Bistro::Model& model)
        {
            constexpr VkFormat format = VK_FORMAT_R8_UNORM;
            constexpr auto required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            VkFormatProperties props{};
            vkGetPhysicalDeviceFormatProperties(_physicalDevice, format, &props);
            if ((props.optimalTilingFeatures & required) != required)
            {
                std::puts("Bistro R8 height targets unavailable, disabling parallax");
                return {};
            }

            // The fourth texture binding is free on non-emissive materials.
            // Exclude alpha-tested surfaces so shadow and Hi-Z coverage stay unchanged.
            for (auto& m : model.materials)
            {
                if (!m.reliefMetres || !m.opaqueAlbedo || m.emission || m.foliage || m.glass || m.window)
                    continue;
                m.depthMap = &images.emplace_back();
                EX_TRY(m.depthMap->init(_device, _deviceMemoryProperties, {512, 512}, format, 1,
                                        VK_SAMPLE_COUNT_1_BIT, 1, imageBarriers,
                                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT));
                m.depthMap->repeat = true;
                _profiler.memory.maps += m.depthMap->allocationBytes();
                ++_heightCount;
            }
            return {};
        }

        Result<> prepareSample() override
        {
            const auto graph = Bistro::environment("EUGENIX_BISTRO_GRAPH");
            if (!graph.empty() && graph != "compiled" && graph != "unified" && graph != "split" &&
                graph != "whole" && graph != "images" && graph != "manual")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_GRAPH must be unified, compiled, split, whole, images or manual");
            _unified = graph.empty() || graph == "unified" || graph == "compiled";
            std::printf("Bistro frame graph %s\n", _unified ? "unified" : "split");
            const auto culling = Bistro::environment("EUGENIX_BISTRO_PASS_CULLING");
            if (!culling.empty() && culling != "on" && culling != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_PASS_CULLING must be on or off");
            _passCulling = _unified && culling != "off";
            const auto layouts = Bistro::environment("EUGENIX_BISTRO_LAYOUTS");
            if (!layouts.empty() && layouts != "auto" && layouts != "local")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_LAYOUTS must be auto or local");
            const auto passes = Bistro::environment("EUGENIX_BISTRO_PASSES");
            if (!passes.empty() && passes != "expanded" && passes != "grouped")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_PASSES must be expanded or grouped");
            _expanded = _unified && passes != "grouped";
            std::printf("Bistro screen passes %s\n", _expanded ? "expanded" : "grouped");
            const auto cameraMode = Bistro::environment("EUGENIX_BISTRO_CAMERA_PASSES");
            if (!cameraMode.empty() && cameraMode != "expanded" && cameraMode != "grouped")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CAMERA_PASSES must be expanded or grouped");
            _cameraPasses = _unified && (cameraMode.empty() ? _expanded : cameraMode == "expanded");
            std::printf("Bistro camera passes %s\n", _cameraPasses ? "expanded" : "grouped");
            _autoLayouts = _unified && layouts != "local";
            std::printf("Bistro image layouts %s\n", _autoLayouts ? "auto" : "local");
            _compiledGraph = graph != "manual";
            _compiledBuffers = _compiledGraph && graph != "images";
            _subresources = _compiledBuffers && graph != "whole";
            if (_subresources)
                EX_ASSIGN(_probePlan, Bistro::PyramidGraph::capture());
            std::printf("Bistro subresources %s | probe faces=%zu\n", _subresources ? "on" : "off", _probePlan.steps.size());
            if (_compiledGraph)
                for (size_t i = 0; i < _bloomPlans.size(); ++i)
                    EX_ASSIGN(_bloomPlans[i], BloomGraph::compile(Bloom(i)));

            const auto aliasing = Bistro::environment("EUGENIX_BISTRO_ALIASING");
            if (!aliasing.empty() && aliasing != "on" && aliasing != "off" && aliasing != "legacy")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_ALIASING must be on, legacy or off");
            _aliasing = aliasing != "off";
            _graphAliasing = _aliasing && aliasing != "legacy" && _subresources;
            const auto images = Bistro::environment("EUGENIX_BISTRO_IMAGE_POOL");
            if (!images.empty() && images != "auto" && images != "packed" && images != "pairs" &&
                images != "fixed" && images != "separate")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_IMAGE_POOL must be auto, packed, pairs, fixed or separate");
            // Grouped and local recorders can use images which are invisible to the layout plan.
            _planScratch = _autoLayouts && _expanded && _cameraPasses && _graphAliasing && images != "fixed";
            _shareScratch = _planScratch && images != "separate";
            _packScratch = _shareScratch && images != "pairs";
            _multiScratch = _packScratch && images != "packed";
            const auto strategy = Bistro::environment("EUGENIX_BISTRO_IMAGE_STRATEGY");
            if (!strategy.empty() && strategy != "auto" && strategy != "first")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_IMAGE_STRATEGY must be auto or first");
            _optimizeScratch = _multiScratch && strategy != "first";
            const auto imageCache = Bistro::environment("EUGENIX_BISTRO_IMAGE_CACHE");
            if (!imageCache.empty() && imageCache != "auto" && imageCache != "prefix")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_IMAGE_CACHE must be auto or prefix");
            _reuseScratch = _optimizeScratch && imageCache != "prefix";
            EX_ASSIGN(_memoryManager.graph, GraphMemoryBudget::parse(Bistro::environment("EUGENIX_BISTRO_GRAPH_BUDGET"),
                                                                     GraphMemoryManager::defaultLimit));
            EX_ASSIGN(_memoryManager.images, GraphMemoryBudget::parse(Bistro::environment("EUGENIX_BISTRO_IMAGE_BUDGET"),
                                                               GraphMemoryBudget::imageLimit));
            const auto captureDir = Bistro::environment("EUGENIX_BISTRO_MEMORY_DIR");
            const auto memoryPath = captureDir.empty() ?
                (std::filesystem::path(SANDBOX_ASSETS) / "../../Build/BistroMemory").lexically_normal() :
                std::filesystem::path(captureDir);
            EX_TRY(_memoryPanel.comparison.configure(memoryPath, Bistro::environment("EUGENIX_BISTRO_MEMORY_CAPTURE")));
            const auto bufferBudget = Bistro::environment("EUGENIX_BISTRO_BUFFER_BUDGET");
            if (bufferBudget == "0")
                _memoryManager.buffers = {0, false};
            else
                EX_ASSIGN(_memoryManager.buffers, GraphMemoryBudget::parse(bufferBudget, GraphMemoryBudget::bufferLimit));
            if (_visualTest)
            {
                const auto replay = Bistro::environment("EUGENIX_BISTRO_EFFECT_REPLAY");
                for (std::string_view remaining = replay; !remaining.empty();)
                {
                    const auto end = remaining.find(',');
                    const auto action = remaining.substr(0, end);
                    if (action == "ao")
                        _effectReplay.push_back(Effect::AO);
                    else if (action == "bloom")
                        _effectReplay.push_back(Effect::Bloom);
                    else if (action == "blur")
                        _effectReplay.push_back(Effect::Blur);
                    else if (action == "direct")
                        _effectReplay.push_back(Effect::Direct);
                    else if (action == "mdi")
                        _effectReplay.push_back(Effect::Mdi);
                    else if (action == "restore")
                        _effectReplay.push_back(Effect::Restore);
                    else
                        return fail(ErrorKind::Initialization, "Expected ao, bloom, blur, direct, mdi or restore in EUGENIX_BISTRO_EFFECT_REPLAY");
                    if (end == std::string_view::npos)
                        break;
                    remaining.remove_prefix(end + 1);
                }
            }
            const auto pool = Bistro::environment("EUGENIX_BISTRO_BUFFER_POOL");
            if (!pool.empty() && pool != "on" && pool != "packed" && pool != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_BUFFER_POOL must be on, packed or off");
            _poolCommands = _graphAliasing && pool != "off";
            _reuseCommands = _poolCommands && pool != "packed";
            const auto barriers = Bistro::environment("EUGENIX_BISTRO_BARRIERS");
            if (!barriers.empty() && barriers != "scoped" && barriers != "broad" && barriers != "batched")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_BARRIERS must be batched, scoped or broad");
            imageBarriers = barriers == "broad" ? BarrierMode::Synchronization2 : BarrierMode::FragmentCompute;
            batchBarriers = barriers.empty() || barriers == "batched";
            std::printf("Bistro barriers %s\n", batchBarriers ? "batched" : barriers.c_str());

            const auto pom = Bistro::environment("EUGENIX_BISTRO_POM");
            if (!pom.empty())
            {
                const auto found = std::find(std::begin(pomModes), std::end(pomModes), pom);
                if (found == std::end(pomModes))
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_POM must be off, low, on or high");
                _pom = int(found - std::begin(pomModes));
            }
            const auto pomShadows = Bistro::environment("EUGENIX_BISTRO_POM_SHADOWS");
            if (!pomShadows.empty() && pomShadows != "on" && pomShadows != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_POM_SHADOWS must be on or off");
            _pomShadows = pomShadows != "off";

            if (!_requestedAF)
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_ANISOTROPY must be 1, 2, 4, 8 or 16");
            const auto bias = Bistro::environment("EUGENIX_BISTRO_MIP_BIAS");
            if (!bias.empty())
            {
                const auto found = std::find(std::begin(biasModes), std::end(biasModes), bias);
                if (found == std::end(biasModes))
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MIP_BIAS must be auto, 0, -0.5, -1, 0.5 or 1");
                _biasMode = int(found - std::begin(biasModes));
            }
            const auto preset = Bistro::environment("EUGENIX_BISTRO_PROFILE");
            if (!preset.empty() && preset != "default" && preset != "performance")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_PROFILE must be default or performance");
            _performanceProfile = preset == "performance";
            std::printf("Bistro startup profile %s\n", _performanceProfile ? "performance" : "default");

            const auto view = Bistro::environment("EUGENIX_BISTRO_CAMERA");
            if (view == "saved")
            {
                if (!_viewpoint.load())
                    return fail(ErrorKind::Asset, "Bistro saved camera missing or invalid");
            }
            else if (!view.empty() && view != "tour")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CAMERA must be tour or saved");
            const auto heap = Bistro::environment("EUGENIX_BISTRO_DESCRIPTOR_HEAP");
            if (!heap.empty() && heap != "on" && heap != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_DESCRIPTOR_HEAP must be on or off");
            const auto memory = Bistro::environment("EUGENIX_BISTRO_HEAP_MEMORY");
            if (!memory.empty() && memory != "local" && memory != "host")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_HEAP_MEMORY must be local or host");
            const auto cache = Bistro::environment("EUGENIX_BISTRO_HEAP_CACHE");
            if (!cache.empty() && cache != "on" && cache != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_HEAP_CACHE must be on or off");
            if (heaps)
            {
                std::printf("Bistro descriptor heaps on | %.2f MiB | %u rows/frame\n",
                            Bistro::VideoMemory::mib(heaps->bytes()), maxDraws);
                std::printf("Bistro heap memory %s\n", heaps->memoryName());
                std::printf("Bistro persistent descriptor cache %s\n",
                            heaps->persistent() ? "on" : cacheHeapDescriptors ? "unavailable" : "off");
            }
            else
                std::printf("Bistro descriptor sets%s\n", heap == "on" ? " | descriptor heaps unavailable" : "");

            const auto preference = Bistro::buildPreference(Bistro::environment("EUGENIX_BISTRO_AS_BUILD"));
            if (!preference)
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_AS_BUILD must be trace, default or build");
            _buildPreference = *preference;
            const auto alpha = Bistro::environment("EUGENIX_BISTRO_SHADOW_ALPHA");
            if (alpha == "mixed")
                _shadowAlpha = Bistro::ShadowAlpha::Mixed;
            else if (alpha == "opaque")
                _shadowAlpha = Bistro::ShadowAlpha::Opaque;
            else if (!alpha.empty() && alpha != "alpha")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_SHADOW_ALPHA must be alpha, mixed or opaque");

            const auto clas = Bistro::environment("EUGENIX_BISTRO_CLAS");
            if (!clas.empty() && clas != "on" && clas != "raw" && clas != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CLAS must be on, raw or off");
            _clas = clas == "on" || clas == "raw";
            _packClas = clas != "raw";
            const auto compact = Bistro::environment("EUGENIX_BISTRO_BLAS_COMPACTION");
            if (!compact.empty() && compact != "on" && compact != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_BLAS_COMPACTION must be on or off");
            _compactBlas = compact == "on";
            const auto opacity = Bistro::environment("EUGENIX_BISTRO_OMM");
            if (!opacity.empty() && opacity != "on" && opacity != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_OMM must be on or off");
            _omm = opacity == "on";
            const auto shadows = Bistro::environment("EUGENIX_BISTRO_SHADOWS");
            _checkerboard = shadows == "checkerboard";
            _pcss = shadows.empty() || shadows == "pcss";
            if (!_pcss && shadows != "pcf" && shadows != "ray" && shadows != "soft" && !_checkerboard)
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_SHADOWS must be pcf, pcss, ray, soft or checkerboard");
            _soft = shadows == "soft" || _checkerboard;
            _rayEnabled = shadows == "ray" || _soft || ((_omm || _compactBlas || _clas) && shadows.empty());

            const auto local = Bistro::environment("EUGENIX_BISTRO_LOCAL_SHADOWS");
            if (!local.empty() && local != "off" && local != "on" && local != "view")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_LOCAL_SHADOWS must be off, on or view");
            _allowLampMaps = _local.enabled = local != "off";
            _local.view = local == "view";

            const auto shadowCache = Bistro::environment("EUGENIX_BISTRO_SHADOW_CACHE");
            if (!shadowCache.empty() && shadowCache != "on" && shadowCache != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SHADOW_CACHE must be on or off");
            _csm.cache = shadowCache != "off";
            const auto csm = Bistro::environment("EUGENIX_BISTRO_CSM");
            if (!csm.empty() && csm != "off" && csm != "on" && csm != "view")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CSM must be off, on or view");
            _csm.enabled = csm != "off";
            _csm.view = csm == "view" && !_local.view;

            const auto radius = Bistro::environment("EUGENIX_BISTRO_PCSS_RADIUS");
            if (!radius.empty())
            {
                const auto* end = radius.data() + radius.size();
                const auto parsed = std::from_chars(radius.data(), end, _pcssRadius);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(_pcssRadius) ||
                    _pcssRadius < .1f || _pcssRadius > 2.f)
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_PCSS_RADIUS must be in [0.1, 2]");
            }

            const auto shading = Bistro::environment("EUGENIX_BISTRO_SHADING");
            if (shading == "compute")
                _shading = Shading::Compute;
            else if (shading == "compute16")
                _shading = Shading::Compute16;
            else if (shading == "deferred")
                _shading = Shading::Deferred;
            else if (!shading.empty() && shading != "forward")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_SHADING must be forward, deferred, compute or compute16");

            const auto directory = Bistro::directory();
            std::printf("Loading Bistro from %s\n", directory.string().c_str());
            Bistro::CookedScene cooked;
            auto& model = cooked.model;
            const auto mode = Bistro::environment("EUGENIX_BISTRO_MESHOPT");
            if (mode == "off")
            {
                model.optimization = Geometry::MeshOptimization::Disabled;
                _optimization = "off";
            }
            else if (mode == "cache")
            {
                model.optimization = Geometry::MeshOptimization::VertexCache;
                _optimization = "cache";
            }
            else if (!mode.empty() && mode != "full")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHOPT must be off, cache or full");

            const auto filter = Bistro::environment("EUGENIX_BISTRO_INDEX_FILTER");
            if (filter == "exact")
                model.filter = Bistro::IndexFilter::Exact;
            else if (filter == "position")
                model.filter = Bistro::IndexFilter::Position;
            else if (!filter.empty() && filter != "off")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_INDEX_FILTER must be off, exact or position");
            _indexFilter = filter.empty() ? "off" : filter;

            const auto lod = Bistro::environment("EUGENIX_BISTRO_LOD");
            if (!lod.empty() && lod != "auto" && lod != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_LOD must be auto or off");
            _autoLod = lod != "off";
            const auto bounds = Bistro::environment("EUGENIX_BISTRO_LOD_BOUNDS");
            if (!bounds.empty() && bounds != "aabb" && bounds != "sphere")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_LOD_BOUNDS must be aabb or sphere");
            _sphereLod = bounds == "sphere";

            const auto frustumTest = Bistro::environment("EUGENIX_BISTRO_FRUSTUM");
            if (!frustumTest.empty() && frustumTest != "on" && frustumTest != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_FRUSTUM must be on or off");
            _frustumEnabled = frustumTest != "off";
            const auto occlusion = Bistro::environment("EUGENIX_BISTRO_OCCLUSION");
            if (!occlusion.empty() && occlusion != "on" && occlusion != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_OCCLUSION must be on or off");
            _occlusionEnabled = occlusion != "off";
            const auto history = Bistro::environment("EUGENIX_BISTRO_MESHLET_HISTORY");
            if (!history.empty() && history != "inline" && history != "packed")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHLET_HISTORY must be inline or packed");
            _packedHistory = history == "packed";

            const auto scope = Bistro::environment("EUGENIX_BISTRO_OCCLUSION_SCOPE");
            if (!scope.empty() && scope != "meshlet" && scope != "primitive" && scope != "hierarchical")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_OCCLUSION_SCOPE must be meshlet, primitive or hierarchical");
            _occlusionScope = scope == "primitive" ? 1 : scope == "hierarchical" ? 2 : 0;

            const auto frustum = Bistro::environment("EUGENIX_BISTRO_FRUSTUM_BOUNDS");
            if (!frustum.empty() && frustum != "aabb" && frustum != "sphere" && frustum != "symmetric")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_FRUSTUM_BOUNDS must be aabb, sphere or symmetric");
            _frustumBounds = frustum == "symmetric" ? 2 : frustum == "sphere" ? 1 : 0;

            const auto lighting = Bistro::environment("EUGENIX_BISTRO_LIGHTING");
            if (!lighting.empty() && lighting != "legacy" && lighting != "pbr")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_LIGHTING must be legacy or pbr");
            _pbr = lighting != "legacy";
            const auto specular = Bistro::environment("EUGENIX_BISTRO_SPECULAR_AA");
            if (!specular.empty() && specular != "off" && specular != "classic" && specular != "filtered")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SPECULAR_AA must be off, classic or filtered");
            _specularAA = specular == "off" ? 0 : specular == "classic" ? 1 : 2;
            const auto aa = Bistro::environment("EUGENIX_BISTRO_AA");
            if (!aa.empty() && aa != "fxaa" && aa != "taa")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_AA must be fxaa or taa");
            _taa = aa.empty() ? _pbr : aa == "taa";
            const auto stability = Bistro::environment("EUGENIX_BISTRO_STABILITY");
            if (!stability.empty() && stability != "on" && stability != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_STABILITY must be on or off");
            _stability = stability != "off";
            const auto tsr = Bistro::environment("EUGENIX_BISTRO_TSR");
            if (!tsr.empty() && tsr != "off" && tsr != "85" && tsr != "75" && tsr != "67")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_TSR must be off, 85, 75 or 67");
            _tsr = tsr == "85" ? 1 : tsr == "75" ? 2 : tsr == "67" ? 3 : 0;
            if (_tsr && !_taa)
                return fail(ErrorKind::Initialization, "TSR requires EUGENIX_BISTRO_AA=taa");
            if (!_drs.configure(Bistro::environment("EUGENIX_BISTRO_DRS")))
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_DRS must be off or a target FPS from 30 to 360");
            if (_drs.enabled && (!_taa || _tsr))
                return fail(ErrorKind::Initialization, "DRS requires TAA and EUGENIX_BISTRO_TSR=off");
            const auto contacts = Bistro::environment("EUGENIX_BISTRO_CONTACT_SHADOWS");
            if (!contacts.empty() && contacts != "on" && contacts != "off" && contacts != "mask")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CONTACT_SHADOWS must be on, off or mask");
            _contacts = contacts != "off";
            _contactView = contacts == "mask";
            if (!_gi.configure(Bistro::environment("EUGENIX_BISTRO_SSGI")))
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SSGI must be off, spatial, temporal or bounce");
            if (!_blur.configure(Bistro::environment("EUGENIX_BISTRO_MOTION_BLUR")))
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MOTION_BLUR must be off, short, cinema or long");
            if (!_dof.configure(Bistro::environment("EUGENIX_BISTRO_DOF")))
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_DOF must be off, tour, close, bokeh or coc");
            if (!_grade.configure(Bistro::environment("EUGENIX_BISTRO_GRADE")))
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_GRADE must be off, neutral, cinema, golden or noir");
            const auto bloom = Bistro::environment("EUGENIX_BISTRO_BLOOM");
            if (!bloom.empty() && bloom != "classic" && bloom != "advanced" && bloom != "lens")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_BLOOM must be classic, advanced or lens");
            _bloomMode = bloom == "classic" ? Bloom::Classic : bloom == "advanced" ? Bloom::Advanced : Bloom::Lens;
            const auto exposure = Bistro::environment("EUGENIX_BISTRO_EXPOSURE");
            if (!exposure.empty() && exposure != "auto" && exposure != "manual" && exposure != "trace")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_EXPOSURE must be auto, manual or trace");
            _autoExposure = exposure != "manual";
            _traceExposure = exposure == "trace";
            const auto weather = Bistro::environment("EUGENIX_BISTRO_WEATHER");
            if (!weather.empty() && weather != "off" && weather != "rain" && weather != "wet")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_WEATHER must be off, rain or wet");
            _weather.mode = weather == "rain" ? 1 : weather == "wet" ? 2 : 0;
            const auto wind = Bistro::environment("EUGENIX_BISTRO_WIND");
            if (!wind.empty() && wind != "on" && wind != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_WIND must be on or off");
            _weather.wind = wind == "on";
            const auto droplets = Bistro::environment("EUGENIX_BISTRO_DROPLETS");
            if (!droplets.empty() && droplets != "on" && droplets != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_DROPLETS must be on or off");
            _droplets = droplets == "on";
            const auto clouds = Bistro::environment("EUGENIX_BISTRO_CLOUDS");
            if (!clouds.empty() && clouds != "off" && clouds != "scattered" && clouds != "overcast")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CLOUDS must be off, scattered or overcast");
            _weather.clouds = clouds == "scattered" ? 1 : clouds == "overcast" ? 2 : 0;
            const auto sky = Bistro::environment("EUGENIX_BISTRO_SKY");
            if (!sky.empty() && sky != "classic" && sky != "physical" && sky != "sunset" && sky != "night")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SKY must be classic, physical, sunset or night");
            _physicalSky = sky != "classic";
            _skyMode = sky == "night" ? 2 : sky == "sunset" ? 1 : 0;
            const auto volume = Bistro::environment("EUGENIX_BISTRO_VOLUMETRICS");
            if (!volume.empty() && volume != "off" && volume != "on" &&
                volume != "scatter" && volume != "transmittance")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_VOLUMETRICS must be off, on, scatter or transmittance");
            _volumetrics = volume != "off";
            const auto rays = Bistro::environment("EUGENIX_BISTRO_GOD_RAYS");
            if (!rays.empty() && rays != "off" && rays != "on")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_GOD_RAYS must be off or on");
            _godRays = rays == "on";
            _volumeView = volume == "scatter" ? 1 : volume == "transmittance" ? 2 : 0;
            const auto haze = Bistro::environment("EUGENIX_BISTRO_HAZE");
            if (!haze.empty())
            {
                const auto* end = haze.data() + haze.size();
                const auto parsed = std::from_chars(haze.data(), end, _haze);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(_haze) || _haze < 0.f || _haze > 2.f)
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_HAZE must be in [0, 2]");
            }
            const auto motionView = Bistro::environment("EUGENIX_BISTRO_MOTION_VIEW");
            const auto motionTest = Bistro::environment("EUGENIX_BISTRO_MOTION_TEST");
            if (!motionView.empty() && motionView != "on" && motionView != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MOTION_VIEW must be on or off");
            if (!motionTest.empty() && motionTest != "on" && motionTest != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MOTION_TEST must be on or off");
            _motionView = motionView == "on";
            _motionTest = motionTest == "on";

            const auto ibl = Bistro::environment("EUGENIX_BISTRO_IBL");
            if (!ibl.empty() && ibl != "on" && ibl != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_IBL must be on or off");
            _ibl = ibl != "off";

            const auto ao = Bistro::environment("EUGENIX_BISTRO_AO");
            if (!ao.empty())
            {
                const auto it = std::ranges::find(aoModes, ao);
                if (it == std::end(aoModes))
                    return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_AO must be ssao, gtao or temporal");
                _aoMode = int(it - std::begin(aoModes));
            }
            const auto aoView = Bistro::environment("EUGENIX_BISTRO_AO_VIEW");
            if (!aoView.empty() && aoView != "on" && aoView != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_AO_VIEW must be on or off");
            _aoView = aoView == "on";

            const auto ssr = Bistro::environment("EUGENIX_BISTRO_SSR");
            if (!ssr.empty() && ssr != "on" && ssr != "off" && ssr != "mask")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SSR must be on, off or mask");
            const auto stochastic = Bistro::environment("EUGENIX_BISTRO_STOCHASTIC_SSR");
            if (!stochastic.empty() && stochastic != "off" && stochastic != "on")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_STOCHASTIC_SSR must be on or off");
            _ssr = ssr != "off";
            _ssrMask = ssr == "mask";
            const auto temporalSSR = Bistro::environment("EUGENIX_BISTRO_TEMPORAL_SSR");
            if (!temporalSSR.empty() && temporalSSR != "on" && temporalSSR != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_TEMPORAL_SSR must be on or off");
            _temporalSSR = temporalSSR != "off";
            if (!_ssrMode.empty() && _ssrMode != "classic" && _ssrMode != "neural" && _ssrMode != "scalar")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SSR_DENOISER must be classic, neural or scalar");
            _neuralSSR = _ssrMode == "neural" || _ssrMode == "scalar";
            if (_neuralSSR)
            {
                // Both paths decode the same FP16 weights. Only the NV path requires shaderFloat16.
                for (unsigned i = 0; i < _ssrWeights.size(); ++i)
                {
                    const auto& weights = i ? Bistro::ssrStochasticWeights : Bistro::ssrWeights;
                    const std::vector<uint32_t> packed(weights.begin(), weights.end());
                    EX_ASSIGN(_ssrWeights[i], geometryBuffer(packed, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
                }
                if (_ssrMode == "neural" && !_config.vulkan.fp16VectorWidth)
                    std::puts("Bistro cooperative vectors unavailable, using scalar SSR");
            }
            if (_ssrCapture.enabled())
                EX_ASSIGN(_ssrCapture.records, storage(Bistro::SSRCapture::bytes));
            std::printf("Bistro SSR tracing | %s\n", _stochasticSSR ? "stochastic GGX" : "mirror");
            std::printf("Bistro SSR denoiser | %s | capture %s\n", ssrFilterName(),
                        _ssrCapture.enabled() ? "on" : "off");

            const auto probes = Bistro::environment("EUGENIX_BISTRO_PROBES");
            if (!probes.empty() && probes != "global" && probes != "local" && probes != "corrected")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_PROBES must be global, local or corrected");
            _probeMode = probes == "global" ? 0 : probes == "local" ? 1 : 2;

            const auto cullProfiler = Bistro::environment("EUGENIX_BISTRO_CULL_PROFILER");
            if (!cullProfiler.empty() && cullProfiler != "on" && cullProfiler != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CULL_PROFILER must be on or off");
            _profileCulling = cullProfiler != "off";

            const auto shadowProfiler = Bistro::environment("EUGENIX_BISTRO_SHADOW_PROFILER");
            if (!shadowProfiler.empty() && shadowProfiler != "on" && shadowProfiler != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_SHADOW_PROFILER must be on or off");
            _profileShadows = shadowProfiler != "off";

            const auto hiz = Bistro::environment("EUGENIX_BISTRO_HIZ_BOUNDS");
            if (!hiz.empty() && hiz != "aabb" && hiz != "sphere" && hiz != "hybrid")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_HIZ_BOUNDS must be aabb, sphere or hybrid");
            _hizBounds = hiz == "hybrid" ? 2 : hiz == "sphere" ? 1 : 0;

            const auto pixels = Bistro::environment("EUGENIX_BISTRO_LOD_PIXEL_BUDGET");
            if (!pixels.empty())
            {
                const auto end = pixels.data() + pixels.size();
                const auto parsed = std::from_chars(pixels.data(), end, _lodPixels);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(_lodPixels) ||
                    _lodPixels < minLodPixels || _lodPixels > maxLodPixels)
                    return fail(ErrorKind::Initialization,
                                "EUGENIX_BISTRO_LOD_PIXEL_BUDGET must be between 0.125 and 512 pixels");
            }

            const auto generation = Bistro::environment("EUGENIX_BISTRO_LOD_GENERATION");
            if (generation.empty() || generation == "independent")
                _lodGeneration = Geometry::LodGeneration::Independent;
            else if (generation == "progressive")
                _lodGeneration = Geometry::LodGeneration::Progressive;
            else
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_LOD_GENERATION must be independent or progressive");

            auto weights = Bistro::environment("EUGENIX_BISTRO_LOD_WEIGHTS");
            if (weights.empty())
                weights = "default";
            const auto profile = std::ranges::find(Bistro::lodWeightProfiles, weights,
                                                   &Bistro::LodWeightProfile::name);
            if (profile == Bistro::lodWeightProfiles.end())
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_LOD_WEIGHTS must be default, no_uv, unit or niagara");
            _lodProfile = *profile;

            const auto errorMode = Bistro::environment("EUGENIX_BISTRO_LOD_ERROR_MODE");
            if (errorMode.empty() || errorMode == "standard")
                _lodError = Geometry::LodErrorMode::Standard;
            else if (errorMode == "clamped")
                _lodError = Geometry::LodErrorMode::Clamped;
            else
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_LOD_ERROR_MODE must be standard or clamped");

            _packing = Bistro::environment("EUGENIX_BISTRO_PACKING");
            if (_packing.empty())
                _packing = "off";
            if (_packing != "off" && _packing != "vertices" && _packing != "meshlets" && _packing != "full")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_PACKING must be off, vertices, meshlets or full");
            const bool compress = _packing == "vertices" || _packing == "full";
            _packMeshlets = _packing == "meshlets" || _packing == "full";

            const auto coneFormat = Bistro::environment("EUGENIX_BISTRO_CONE_FORMAT");
            if (!coneFormat.empty() && coneFormat != "float" && coneFormat != "snorm8")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CONE_FORMAT must be float or snorm8");
            const auto coneBounds = Bistro::environment("EUGENIX_BISTRO_CONE_BOUNDS");
            if (!coneBounds.empty() && coneBounds != "apex" && coneBounds != "sphere")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_CONE_BOUNDS must be apex or sphere");
            _cones = {.snorm = _config.vulkan.taskShader && coneFormat == "snorm8",
                      .sphere = _config.vulkan.taskShader && coneBounds == "sphere"};

            const auto remap = Bistro::environment("EUGENIX_BISTRO_VERTEX_REMAP");
            if (remap == "exact")
                model.remap = Bistro::VertexRemap::Exact;
            else if (remap == "packed")
            {
                if (!compress)
                    return fail(ErrorKind::Initialization,
                                "Packed vertex remap requires EUGENIX_BISTRO_PACKING=vertices or full");
                model.remap = Bistro::VertexRemap::Packed;
            }
            else if (!remap.empty() && remap != "off")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_VERTEX_REMAP must be off, exact or packed");
            _vertexRemap = remap.empty() ? "off" : remap;

            EX_ASSIGN(_meshGroupSize, groupSize("EUGENIX_BISTRO_MESH_GROUP_SIZE"));
            EX_ASSIGN(_taskGroupSize, groupSize("EUGENIX_BISTRO_TASK_GROUP_SIZE"));

            const auto size = Bistro::environment("EUGENIX_BISTRO_MESHLET_TRIANGLES");
            if (size.empty() || size == "124")
                _maxTriangles = Bistro::MeshletBuilder::defaultTriangles;
            else if (size == "96")
                _maxTriangles = Bistro::MeshletBuilder::niagaraTriangles;
            else
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHLET_TRIANGLES must be 96 or 124");

            const auto build = Bistro::environment("EUGENIX_BISTRO_MESHLET_BUILD");
            if (build.empty() || build == "scan")
                _meshletBuild = Bistro::MeshletBuild::Scan;
            else if (build == "spatial")
                _meshletBuild = Bistro::MeshletBuild::Spatial;
            else if (build == "raster")
                _meshletBuild = Bistro::MeshletBuild::Raster;
            else if (build == "hybrid")
                _meshletBuild = Bistro::MeshletBuild::Hybrid;
            else
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_MESHLET_BUILD must be scan, spatial, raster or hybrid");

            // Hybrid keeps the same partition when switching between CLAS and BLAS in ImGui.
            if (_config.vulkan.rayQuery || _meshletBuild == Bistro::MeshletBuild::Hybrid)
                EX_TRY(_rayLod.policy.configure());

            const auto order = Bistro::environment("EUGENIX_BISTRO_MESHLET_ORDER");
            if (!order.empty() && order != "scan" && order != "level1")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_MESHLET_ORDER must be scan or level1");
            // An indexed-only device has no mesh shader payload. Reuse its original cache key.
            _meshletOrder = order == "level1" && _config.vulkan.meshShader
                                ? Bistro::MeshletOrder::Level1
                                : Bistro::MeshletOrder::Scan;
            const Bistro::CookOptions options{.optimization = model.optimization,
                                              .filter = model.filter,
                                              .remap = model.remap,
                                              .lodError = _lodError,
                                              .lodGeneration = _lodGeneration,
                                              .lodProfile = _lodProfile,
                                              .meshletOrder = _meshletOrder,
                                              .meshletBuild = _meshletBuild,
                                              .maxTriangles = _maxTriangles,
                                              .rayLod = _rayLod.policy,
                                              .cones = _cones,
                                              .packVertices = compress,
                                              .packMeshlets = _packMeshlets,
                                              .meshShader = _config.vulkan.meshShader,
                                              .taskShader = _config.vulkan.taskShader,
                                              .clusters = _config.vulkan.clusterAcceleration};
            EX_TRY(_geometryCache.prepare(directory, options, cooked));
            if (_config.vulkan.rayQuery)
                EX_TRY(_rayLod.prepare(cooked));
            auto maps = Bistro::bindMaps(directory, model);
            _totalTriangles = cooked.triangles;
            _lod0 = cooked.meshlets.lod0Stats(_maxTriangles);
            std::printf("Bistro meshlet build %s | %u LOD0 clusters | %.2f triangles/cluster | "
                        "%.2f total AABB area\n",
                        Bistro::meshletBuildName(_meshletBuild), cooked.meshlets.levels[0],
                        _lod0.trianglesPerMeshlet, _lod0.area);
            if (_lod0.vertexRefs)
                std::printf("Bistro LOD0 vertex references | %llu local | %.4f per triangle\n",
                            static_cast<unsigned long long>(_lod0.vertexRefs),
                            double(_lod0.vertexRefs) / _totalTriangles);

            if (_meshletBuild == Bistro::MeshletBuild::Hybrid)
            {
                _hybrid = cooked.meshlets.hybridStats(cooked.rayLevels);
                std::printf("Bistro hybrid meshlets | %u spatial | %u raster | spatial LOD 0/1/2 %u / %u / %u\n",
                            _hybrid.spatial, _hybrid.raster, _hybrid.levels[0], _hybrid.levels[1],
                            _hybrid.levels[2]);
            }

            std::printf("Bistro meshlet size | %u vertices / %u triangles | LOD0 peak %u | %u at limit\n",
                        Bistro::MeshletData::maxVertices, _maxTriangles, _lod0.peakTriangles, _lod0.atLimit);

            // Count generated levels on both import and cache hits, independently of camera selection.
            std::array<uint32_t, 2> lodTriangles{};
            _lodPrimitives = {};
            for (const auto& part : model.primitives)
            {
                for (size_t i = 0; i < part.lods.size(); ++i)
                {
                    _lodPrimitives[i] += part.lods[i].count != 0;
                    lodTriangles[i] += part.lods[i].count / 3;
                }
            }
            std::printf("Bistro LOD generation %s | LOD0 %u triangles\n", lodGenerationName(), _totalTriangles);
            std::printf("Bistro LOD weights %s | normal %.1f | UV %.1f\n",
                        _lodProfile.name, model.lodWeights.normal, model.lodWeights.uv);
            if (model.lodGenerationMs > 0.)
                std::printf("Bistro LOD build | %.3f ms\n", model.lodGenerationMs);
            std::printf("Bistro LOD error %s | LOD1 / LOD2 | %u / %u primitives | %u / %u triangles\n",
                        lodErrorName(), _lodPrimitives[0], _lodPrimitives[1], lodTriangles[0], lodTriangles[1]);
            _filtering = model.filtering;
            std::printf("Bistro index filter %s | %u -> %u triangles | %u degenerate | %u duplicates | "
                        "%u primitives changed | %u empty\n",
                        _indexFilter.c_str(), _totalTriangles + _filtering.removed(), _totalTriangles,
                        _filtering.degenerate, _filtering.duplicates, _filtering.affected, _filtering.empty);
            _remapping = model.remapping;
            if (model.remap != Bistro::VertexRemap::Off)
                std::printf("Bistro vertex remap %s | %u -> %u vertices | %u duplicates | %u unused | "
                            "%u primitives changed\n",
                            _vertexRemap.c_str(), _remapping.input, _remapping.output(), _remapping.duplicates,
                            _remapping.unused, _remapping.affected);
            const auto lodBytes = (model.indices.size() - size_t(_totalTriangles) * 3) * sizeof(uint32_t);
            std::printf("Bistro LOD indices | %.2f MiB extra\n", Bistro::VideoMemory::mib(lodBytes));
            _traffic = model.stats;
            const auto& [before, after] = _traffic;
            std::printf("Bistro meshopt %s | vertices %llu -> %llu | ACMR %.4f -> %.4f | "
                        "simulated fetch %.2f -> %.2f MiB\n",
                        _optimization, static_cast<unsigned long long>(before.vertices),
                        static_cast<unsigned long long>(after.vertices), before.acmr(), after.acmr(),
                        Bistro::VideoMemory::mib(before.fetchedBytes),
                        Bistro::VideoMemory::mib(after.fetchedBytes));
            std::printf("Bistro | %u triangles | %zu primitives | %zu groups | %zu maps\n", _totalTriangles,
                        model.primitives.size(), model.groups.size(), maps.size());
            EX_TRY(prepareGeometry(cooked));
            EX_TRY(prepareTextures(maps, directory));
            EX_TRY(prepareHeightMaps(model));
            for (const auto& map : maps)
                _profiler.memory.maps += (*map.destination)->allocationBytes();
            _primitives = std::move(model.primitives);
            _groups = std::move(model.groups);
            _materials = std::move(model.materials);
            _clusterGeometry = std::move(cooked.clusters);
            // Populate the runtime flag after both import and cache load. Parent entries
            // follow the batch table, in the same order as the original primitives.
            auto& meshlets = cooked.meshlets;
            if (!meshlets.groups.empty())
            {
                for (size_t i = 0; i < _primitives.size(); ++i)
                    meshlets.groups[meshlets.batchCount + i].range.z = _materials[_primitives[i].material].foliage;
            }
            EX_TRY(prepareIndirect(meshlets));
            if (_meshletView && !usesMeshShader())
            {
                std::puts("Bistro meshlet view requires meshshader or taskshader, using off");
                _meshletView = 0;
            }
            _canClas = _canClas && !_clusterGeometry.ranges.empty();
            if (_clas && !_canClas)
            {
                _clas = false;
                std::puts("Bistro CLAS unavailable, using standard shadows");
            }
            if (_meshData)
                std::printf("Bistro meshlet order %s | %u meshlets | %zu words\n", meshletOrderName(),
                            _meshletCount, cooked.meshlets.words.size());
            else if (order == "level1")
                std::puts("Bistro meshlet order unavailable, using indexed geometry");
            if (_packMeshlets && !_meshData)
                std::puts("Bistro meshlet packing unavailable, using indexed geometry");
            VkFormatProperties probeFormat{};
            vkGetPhysicalDeviceFormatProperties(_physicalDevice, hdr, &probeFormat);
            constexpr auto blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            const uint32_t levels = (probeFormat.optimalTilingFeatures & blit) == blit ? 10u : 1u;
            EX_ASSIGN(_probe, texture({768, 768}, hdr, 6, VK_SAMPLE_COUNT_1_BIT, levels));
            EX_ASSIGN(_skyView, texture({256, 128}, hdr));
            _sky.program.depthWrite = false;
            _sky.program.compare = VK_COMPARE_OP_EQUAL;
            EX_ASSIGN(_probeDepth, texture({768, 768}, VK_FORMAT_D32_SFLOAT));
            // Explicit opt-out and non-raster presets retain the original 4096-square allocation.
            const uint32_t extra = useCSM() ? Bistro::CascadedShadows::tileSize : 0;
            _csm.enabled = extra != 0;
            EX_ASSIGN(_shadow, shadowAtlas(shadowSize + extra));
            _profiler.memory.lighting =
                _probe->allocationBytes() + _probeDepth->allocationBytes() + _shadow->allocationBytes() +
                _skyView->allocationBytes();
            _rain.program.blend = Blend::Add;
            _rain.program.depthWrite = false;
            _initialShelter = _hasShelter = useWeather();
            if (_allowLampMaps || _hasShelter)
            {
                EX_ASSIGN(_lampAtlas, texture(atlasExtent(night(), _hasShelter), VK_FORMAT_D32_SFLOAT));
                _initialLampAtlas = _lampAtlas;
                _profiler.memory.lighting += _lampAtlas->allocationBytes();
            }

            if (_maxLightGroup)
            {
                EX_ASSIGN(_irradiance, texture({32, 32}, hdr, 6));
                EX_ASSIGN(_prefilter, texture({256, 256}, hdr, 6, VK_SAMPLE_COUNT_1_BIT, specularLevels));
                EX_ASSIGN(_brdfLut, texture({256, 256}, hdr));
                _profiler.memory.lighting += _irradiance->allocationBytes() + _prefilter->allocationBytes() +
                                             _brdfLut->allocationBytes();
                for (auto& map : _localMaps)
                {
                    EX_ASSIGN(map, texture(_prefilter->extent, hdr, 6, VK_SAMPLE_COUNT_1_BIT, specularLevels));
                    _profiler.memory.lighting += map->allocationBytes();
                }
            }
            else if (_ibl)
            {
                std::puts("Bistro IBL unavailable on graphics queue, using analytic lighting");
                _ibl = false;
            }
            EX_TRY(prepareGrading());
            return prepareExposure();
        }

        using Resolution = Bistro::DynamicResolution;
        using FrameGraph = Bistro::FrameGraph;
        using Stage = FrameGraph::Stage;
        using BloomGraph = Bistro::BloomGraph;
        using LightingGraph = Bistro::LightingGraph;
        using CullingGraph = Bistro::CullingGraph;

        // SampleApp owns the images until the next resize. Each visited level keeps
        // its own render-sized targets, so switching never waits for in-flight frames.
        struct SceneTargets
        {
            Texture *sceneColor{}, *depth{}, *hdr{}, *air{}, *lens{};
            TransientImagePool::Slot* atmosphereSlot{};
            TransientImagePool::Usage lightingUsage{};
            std::array<Texture*, BloomGraph::levels> bloom{};
            std::array<Texture*, 3> gbuffer{};
            Texture *pyramid{}, *atlas{}, *ssrColor{}, *ssrReceiver{}, *ssrReference{}, *aoRaw{};
            Texture *sunMask{}, *filteredMask{};
            std::array<Texture*, 2> shadowHistory{}, ssrHistory{}, giHistory{}, aoHistory{};

            bool sharedAO() const
            {
                return atmosphereSlot && aoRaw == &atmosphereSlot->image(1);
            }

            std::array<Texture*, 6> surfaceInputs(Texture* extra) const
            {
                return {gbuffer[0], gbuffer[1], gbuffer[2], depth, extra};
            }
        };

        void sampleResources(ResourceCatalog& list) override
        {
            if (!_targets)
                return;
            const auto& targets = *_targets;
            list.transient("Bistro color", targets.sceneColor);
            list.add("Bistro depth", targets.depth);
            list.transient("G-Buffer base + roughness", targets.gbuffer[0]);
            list.transient("G-Buffer packed normals", targets.gbuffer[1]);
            list.transient("G-Buffer emission + metal", targets.gbuffer[2]);
            list.transient("HDR lighting", targets.hdr);
            list.add("Depth pyramid", targets.pyramid);
            list.add("Shadow atlas", targets.atlas);
            list.transient("Sun mask", targets.sunMask);
            list.transient("Filtered shadow", targets.filteredMask);
            // SSR color can rotate into the temporal history.
            list.add("SSR color", targets.ssrColor);
            list.add("SSR receiver", targets.ssrReceiver);
            list.add("SSR reference", targets.ssrReference);
            list.transient("DOF near", _nearField);
            list.transient("DOF packed", _displayPacked);
            list.transient("DOF far", _displayFar);
            list.transient("Motion tiles", _displayTiles);
            list.transient("Motion neighbors", _displayNeighbors);
            list.transient("Display motion", _displayMotion);
            list.transient("Display scratch", _displayScratch);
            for (size_t i = 0; i < _taaHistory.size(); ++i)
                list.add(std::format("TAA history {}", i), _taaHistory[i]);
            list.transient("GTAO raw", targets.aoRaw);
            list.transient("Atmosphere", targets.air);
            list.transient("Lens", targets.lens);
            for (size_t i = 0; i < targets.bloom.size(); ++i)
                list.transient(std::format("Bloom {}", i), targets.bloom[i]);
            for (size_t i = 0; i < targets.shadowHistory.size(); ++i)
            {
                list.add(std::format("Shadow history {}", i), targets.shadowHistory[i]);
                list.add(std::format("SSR history {}", i), targets.ssrHistory[i]);
                list.add(std::format("GI history {}", i), targets.giHistory[i]);
                list.add(std::format("AO history {}", i), targets.aoHistory[i]);
            }
            if (_frameIndex < _indirectFrames.size())
            {
                // Keep the command catalog scoped to the acquired frame in both modes.
                // Otherwise SampleApp also enumerates the other slot's unpooled buffers.
                if (!_poolCommands)
                    for (size_t i = 0; i < _indirectFrames.size(); ++i)
                        if (i != _frameIndex)
                        {
                            const auto& other = _indirectFrames[i];
                            for (auto* buffer : {other.commands, other.gathered, other.occluders})
                                if (buffer)
                                    list.known.insert(buffer);
                        }
                const auto& slot = _indirectFrames[_frameIndex];
                list.add("Indirect commands", slot.commands);
                list.add("Gathered commands", slot.gathered);
                list.add("Occluder commands", slot.occluders);
                list.add("Early counters", slot.earlyCounters);
                list.add("Mesh counter readback", slot.meshCounters);
                list.add("Visibility counters", slot.counters);
            }
            if (_frameIndex < _exposureSlots.size())
                list.add("Metered exposure", _exposureSlots[_frameIndex].buffer);
            list.add("Exposure histogram", _histogram);
            list.add("Exposure history", _exposureHistory);
            list.add("Primitive groups", _gpuGroups);
            BufferView::PositionDecoder decode;
            if (_city.layout.strides[0] == 16)
            {
                Bistro::VertexCodec codec(vec3(0.f));
                codec.step = _positionStep;
                decode = [codec](glm::uvec4 words) { return codec.position(words); };
            }
            list.add("Bistro vertices", _city.streams[0], std::move(decode));
            list.add("Bistro indices", _city.indices);
            list.add("Materials", _gpuMaterials);
            list.add("Primitives", _gpuPrimitives);
            list.add("Meshlets", _meshlets);
            list.add("Meshlet groups", _meshletGroups);
            list.add("Meshlet data", _meshData);
            list.add("SSR weights", _ssrWeights[0]);
            list.add("Stochastic SSR weights", _ssrWeights[1]);
            list.add("Color grading LUT", _gradeLut);
        }

        unsigned renderScale() const
        {
            return Resolution::scales[_activeLevel];
        }

        float mipBias() const
        {
            // Recover some detail lost at reduced resolution without fully undoing prefiltering.
            if (!_biasMode)
                return .5f * std::log2(float(renderScale()) / 100.f);
            return biasValues[_biasMode - 1];
        }

        bool usePomShadows() const
        {
            return _pbr && _heightCount && _pom && _pomShadows;
        }

        void cameraFiltering(Params& p) const
        {
            // The light-space projection is only needed by the later volumetric pass.
            p.shafts.x = float(usePomShadows());
            p.shafts.w = _pbr && _heightCount ? pomScale[_pom] : 0.f;
            p.shafts.y = mipBias();
            p.shafts.z = materialAnisotropy;
        }

        int requestedLevel() const
        {
            return !_taa ? 0 : _drs.enabled ? _drs.level : _tsr;
        }

        bool useTSR() const
        {
            // Keep the same reconstruction, jitter sequence and pass layout even at 100%.
            return useTAA() && (_drs.enabled || _tsr != 0);
        }

        Result<> resizeSample() override
        {
            _staticCascades = nullptr;
            _csm.invalidate();
            _cloudShadow = nullptr;
            _shadowCenter.reset();
            if (_cloudNoise)
            {
                _cloudNoise = nullptr;
                _noiseReady = _lightingReady = false;
            }
            // A larger atlas allocated when switching to night belongs to the resize targets.
            if (_lampAtlas != _initialLampAtlas)
            {
                _lampAtlas = _initialLampAtlas;
                _hasShelter = _initialShelter;
                _local.ready = _lightingReady = false;
            }
            _transients.clear();
            _scratchPool.clear();
            _scratchTarget = nullptr;
            _scratchBlocks.clear();
            _imageOwners.clear();
            _scratchUsage = {};
            _scratchStats = {};
            _scratchResident = 0;
            _graphTimeline.drain();
            _memoryProfile.resetImages();
            _scratchEvictions = 0;
            _scratchFreed = 0;
            _targetSets = {};
            _targets = nullptr;
            _taaHistory = {};
            _nearField = _displayMotion = _displayScratch = nullptr;
            _displayTiles = _displayNeighbors = _displayPacked = _displayFar = nullptr;
            _profiler.memory.targets = color->allocationBytes() + depth->allocationBytes();
            _profiler.memory.gbuffer = 0;
            restart();
            return selectResolution();
        }

        Result<> selectResolution()
        {
            const int next = requestedLevel();
            if (_targets && next == _activeLevel)
                return {};

            // Scratch views are borrowed from the current plan. A dormant DRS
            // level may outlive their heap and will bind fresh views on return.
            if (_targets && _planScratch)
            {
                _targets->air = _targets->aoRaw = _targets->lens = nullptr;
                _targets->bloom.fill(nullptr);
            }
            _activeLevel = next;
            _targets = &_targetSets[next];
            // Reprojection at display resolution and camera/object motion survive.
            // Lower-resolution histories are stale even when returning to a cached level.
            resetSceneHistory();
            auto scaled = [scale = renderScale()](uint32_t n) { return std::max(1u, (n * scale + 50) / 100); };
            _renderExtent = {scaled(extent.width), scaled(extent.height)};
            _canSpd = _spdScratch && _renderExtent.width <= 4096 && _renderExtent.height <= 4096;
            if (_targets->hdr)
                return {};
            _targets->sceneColor = color;
            if (renderScale() != 100)
            {
                EX_ASSIGN(_targets->sceneColor, texture(_renderExtent));
            }
            EX_ASSIGN(_targets->hdr, texture(_renderExtent));
            EX_ASSIGN(_targets->depth, texture(_renderExtent, VK_FORMAT_D32_SFLOAT));
            _debug.name(VK_OBJECT_TYPE_IMAGE, _targets->sceneColor->handle(), "Bistro scene color");
            _debug.name(VK_OBJECT_TYPE_IMAGE, _targets->hdr->handle(), "Bistro HDR");
            _debug.name(VK_OBJECT_TYPE_IMAGE, _targets->depth->handle(), "Bistro depth");
            if (_requestSpd && !_canSpd)
                std::puts("Bistro spd unavailable, using mips");
            _bloomUp.program.blend = Blend::Alpha;
            auto& targets = _profiler.memory.targets;
            targets += _targets->hdr->allocationBytes() + _targets->depth->allocationBytes();
            if (_targets->sceneColor != color)
                targets += _targets->sceneColor->allocationBytes();
            if (_planScratch)
                return {};

            auto size = _renderExtent;
            for (auto& level : _targets->bloom)
            {
                size = {std::max(1u, size.width / 2), std::max(1u, size.height / 2)};
                EX_ASSIGN(level, texture(size));
            }
            EX_ASSIGN(_targets->lens, texture(_targets->bloom[1]->extent));
            const auto half = _targets->bloom.front()->extent;
            if (_aliasing && temporalGTAO() && !inspectingImage("GTAO raw"))
            {
                EX_ASSIGN(_targets->atmosphereSlot,
                          _transients.createPair(_physicalDevice, _device, _deviceMemoryProperties, half, imageBarriers));
            }
            if (auto* slot = _targets->atmosphereSlot)
            {
                _targets->air = &slot->owner;
                _targets->aoRaw = &slot->image(1);
                _debug.name(VK_OBJECT_TYPE_IMAGE, slot->owner.handle(), "Bistro atmosphere");
                _debug.name(VK_OBJECT_TYPE_IMAGE, slot->image(1).handle(), "Bistro GTAO raw (alias)");
            }
            else
                EX_ASSIGN(_targets->air, texture(half));
            std::printf("Bistro transient images %s | %ux%u | saved=%llu\n",
                        _targets->sharedAO() ? "shared" : "separate", half.width, half.height,
                        _targets->sharedAO() ? _targets->air->allocationBytes() : 0ull);
            targets += _targets->air->allocationBytes() + _targets->lens->allocationBytes();
            for (const auto* level : _targets->bloom)
                targets += level->allocationBytes();
            return {};
        }

        bool usesGBuffer() const
        {
            return _shading != Shading::Forward;
        }

        bool useSSR() const
        {
            return _ssr && useIBL() && _canDepthPyramid;
        }

        bool useTemporalSSR() const
        {
            return useSSR() && _temporalSSR;
        }

        bool useShadowCache() const
        {
            return useCSM() && useWind() && _csm.cache;
        }

        bool useCSM() const
        {
            return _pbr && !_rayEnabled && _csm.enabled;
        }

        bool useClouds() const
        {
            return usePhysicalSky() && _weather.clouds != 0;
        }

        bool useWeather() const
        {
            return _pbr && _weather.mode != 0;
        }

        bool drawDroplets() const
        {
            return _droplets && drawRain();
        }

        bool drawRain() const
        {
            return _weather.mode == 1 && useCameraEffects() && !(_dof.enabled && _dof.visualize);
        }

        VkExtent2D atlasExtent(bool nightMode, bool shelter) const
        {
            const uint32_t lamps = _allowLampMaps ? LocalShadows::height(nightMode) : 0;
            return {LocalShadows::width, lamps + (shelter ? Bistro::Weather::tile : 0)};
        }

        bool useLocalShadows() const
        {
            return _pbr && _local.enabled;
        }

        bool showShadowView() const
        {
            return ((useLocalShadows() && _local.view) || (useCSM() && _csm.view)) &&
                   !volumeView() && !showContacts() && !_meshletView && !_aoView &&
                   !(useSSR() && _ssrMask) && !(_run.finished && usesGBuffer() && _inspect);
        }

        bool showLocalShadows() const
        {
            return useLocalShadows() && _local.view && showShadowView();
        }

        void changeShadowView(bool selected, bool& other)
        {
            if (selected)
            {
                other = false;
                selectVolumeView(0);
            }
            restart();
        }

        bool usePCSS() const
        {
            return _pbr && _pcss && !_rayEnabled;
        }

        bool useContacts() const
        {
            // Ray queries already see these nearby blockers.
            return _pbr && _contacts && !_rayEnabled && !_meshletView;
        }

        bool showContacts() const
        {
            return useContacts() && _contactView && !_aoView && !(useSSR() && _ssrMask);
        }

        Texture* lightingTarget() const
        {
            // The final composite does not need color until after SSR and bloom.
            // Reuse it for indirect light, local lights and raster visibility.
            return useContacts() ? _targets->sceneColor : _targets->hdr;
        }

        bool usePhysicalSky() const
        {
            return _pbr && _physicalSky;
        }

        bool night() const
        {
            return usePhysicalSky() && _skyMode == 2;
        }

        float exposureCompensation() const
        {
            // Preserve a lower night-time key after the automatic meter has adapted.
            return _compensation - (night() ? 1.45f : 0.f);
        }

        bool drawSkyBackground() const
        {
            return usePhysicalSky() && !showShadowView() && !showBounce() && !_meshletView && !_aoView && !showContacts() &&
                   !(useSSR() && _ssrMask) && !volumeView();
        }

        bool useVolumetrics() const
        {
            return _pbr && _volumetrics;
        }

        bool useGodRays() const
        {
            return useVolumetrics() && _godRays;
        }

        int volumeView() const
        {
            if (!useVolumetrics() || _meshletView || _aoView || showContacts() || (useSSR() && _ssrMask) ||
                (_run.finished && usesGBuffer() && _inspect))
                return 0;
            return _volumeView;
        }

        void selectVolumeView(int view)
        {
            _volumeView = view;
            _contactView = _aoView = _ssrMask = _motionView = false;
            _inspect = 0;
            resetHistory();
        }

        bool sceneView() const
        {
            // Keep the original sampling grid and presentation for diagnostic views.
            return !showShadowView() && !volumeView() && !showContacts() && !_meshletView && !_aoView && !(useSSR() && _ssrMask) &&
                   !(_run.finished && usesGBuffer() && _inspect);
        }

        bool useSSGI() const
        {
            return _pbr && _gi.enabled && sceneView() && !(_taa && _motionView) &&
                   !(_dof.enabled && _dof.visualize);
        }

        bool showBounce() const
        {
            return _gi.view && useSSGI();
        }

        bool useTAA() const
        {
            return _taa && sceneView() && !showBounce();
        }

        bool useCameraEffects() const
        {
            return _pbr && sceneView() && !(_taa && _motionView) && !showBounce();
        }

        bool useDepthOfField() const
        {
            return _dof.enabled && useCameraEffects();
        }

        bool useMotionBlur() const
        {
            return _blur.enabled && useCameraEffects() && !(_dof.enabled && _dof.visualize);
        }

        bool useMotionVectors() const
        {
            return useTAA() || useMotionBlur();
        }

        bool useGrading() const
        {
            return _gradeLut && _grade.enabled && useCameraEffects() && !(_dof.enabled && _dof.visualize);
        }

        bool useAutoExposure() const
        {
            return _exposureHistory && _autoExposure && useCameraEffects();
        }

        using Bloom = Bistro::Bloom;
        static constexpr const char* bloomModes[] = {"classic", "advanced", "lens"};

        Bloom activeBloom() const
        {
            return useCameraEffects() ? _bloomMode : Bloom::Classic;
        }

        bool useGTAO() const
        {
            return _pbr && _aoMode != 0;
        }

        bool temporalGTAO() const
        {
            return useGTAO() && _aoMode == 2;
        }

        bool needsSurfaceData() const
        {
            // Wind motion reads the material class even when forward shading has no other MRT consumers.
            return usesGBuffer() || useSSR() || useGTAO() || (_pbr && (_contacts || _gi.enabled)) ||
                   (useWind() && (_taa || _blur.enabled));
        }

        Result<> prepareGBuffer()
        {
            // Like the optional Hi-Z targets, these live until the next resize.
            const bool blurScratch = !useTSR() && useMotionBlur() && (!useTAA() || useDepthOfField());
            if ((useSSR() || (blurScratch && !planCameraScratch())) && !_targets->ssrColor)
            {
                EX_ASSIGN(_targets->ssrColor, texture(_renderExtent));
                _debug.name(VK_OBJECT_TYPE_IMAGE, _targets->ssrColor->handle(), "Bistro SSR / blur scratch");
                _profiler.memory.targets += _targets->ssrColor->allocationBytes();
            }
            if (useTemporalSSR() && !_targets->ssrReceiver)
            {
                for (auto& target : _targets->ssrHistory)
                {
                    EX_ASSIGN(target, texture(_renderExtent));
                    _profiler.memory.targets += target->allocationBytes();
                }
                EX_ASSIGN(_targets->ssrReceiver, texture(_renderExtent));
                _profiler.memory.targets += _targets->ssrReceiver->allocationBytes();
                if (_ssrCapture.enabled())
                {
                    EX_ASSIGN(_targets->ssrReference, texture(_renderExtent));
                    _profiler.memory.targets += _targets->ssrReference->allocationBytes();
                }
            }
            if (!needsSurfaceData() || _targets->gbuffer.front())
                return {};
            for (auto& target : _targets->gbuffer)
            {
                EX_ASSIGN(target, texture(_renderExtent, VK_FORMAT_R8G8B8A8_UNORM));
                target->nearest = true;
                _profiler.memory.gbuffer += target->allocationBytes();
                _profiler.memory.targets += target->allocationBytes();
            }
            if (_debug.namesEnabled())
                for (size_t i = 0; i < _targets->gbuffer.size(); ++i)
                    _debug.name(VK_OBJECT_TYPE_IMAGE, _targets->gbuffer[i]->handle(),
                                std::format("Bistro G-Buffer [{}]", i).c_str());
            return {};
        }

        bool softShadows() const
        {
            return _rayEnabled && _soft;
        }

        bool checkerboardShadows() const
        {
            return softShadows() && _checkerboard;
        }

        Bistro::PassMode passMode() const
        {
            using Bistro::PassMode;
            if (checkerboardShadows())
                return PassMode::Checkerboard;
            if (softShadows())
                return PassMode::Soft;
            if (_rayEnabled)
                return PassMode::Ray;
            return usesGBuffer() ? PassMode::Deferred : PassMode::Forward;
        }

        const char* shadowMode() const
        {
            switch (passMode())
            {
            case Bistro::PassMode::Checkerboard:
                return "checkerboard";
            case Bistro::PassMode::Soft:
                return "soft";
            case Bistro::PassMode::Ray:
                return "ray";
            default:
                return usePCSS() ? "pcss" : "pcf";
            }
        }

        void resetSceneHistory()
        {
            _historyValid = false;
            _shadowFrame = 0;
            _ssrSequence = _ssrFrame = 0;
            _giFrame = 0;
            _aoFrame = 0;
        }

        void resetHistory()
        {
            resetSceneHistory();
            _motionFrame = _taaFrame = 0;
        }

        void restart()
        {
            _post.program.fragment = useGTAO() ? "BistroPostGTAO.frag" : "BistroPost.frag";
            _surface.program.fragment = usesGBuffer() ? "BistroGBuffer.frag" :
                                        needsSurfaceData() ? "BistroForwardSSR.frag" : "Bistro.frag";
            _bindless.program.fragment = usesGBuffer() ? "BistroBindlessGBuffer.frag" :
                                         needsSurfaceData() ? "BistroBindlessForwardSSR.frag" : "BistroBindless.frag";
            _meshSurface.program.fragment = _bindless.program.fragment;
            _taskSurface.program.fragment = usesGBuffer() ? "BistroTaskGBuffer.frag" :
                                            needsSurfaceData() ? "BistroTaskForwardSSR.frag" : "BistroTask.frag";
            _inspect = 0;
            _run = {};
            _run.shading = _shading;
            _measuredTrack = false;
            resetHistory();
            _csm.updates = {};
            _csm.staticUpdates = {};
            _heapStats = {};
            _profiler.reset();
            refreshMemory();
            _panelVisible = false;
            _pending.assign(frameCount(), std::nullopt);
            _resolutionSlots.assign(frameCount(), {});
            _timingSlots.assign(frameCount(), {});
            _drs.reset();
            _meterValid = false;
            _meterReading.reset();
            for (auto& slot : _exposureSlots)
                slot.pending = false;
            if (_viewpoint.active)
                _fixedCamera = _viewpoint.camera;
            else
            {
                _fixedCamera.reset();
                _preview = 0;
            }
        }

        GraphMemoryManager::Stats graphMemoryStats() const
        {
            const auto& buffers = _commandPools.stats();
            return {{_optimizeScratch ? _scratchResident : 0, buffers.resident},
                    {_optimizeScratch ? _scratchUsage.bytes : 0, buffers.resident - buffers.idle},
                    _memoryManager.limit, _graphFreed, _graphEvictions};
        }

        void updateCeilings(GraphMemoryManager::Usage active)
        {
            const auto limits = _memoryManager.ceilings(active);
            if (limits.images < _scratchLimit && _scratchUsage.bytes > limits.images)
                _scratchTarget = nullptr; // Retry placement if available space shrank.
            _scratchLimit = limits.images;
            _commandLimit = limits.buffers;
        }

        void refreshMemory()
        {
            _profiler.memory.local = DeviceLocalMemory::query(_physicalDevice, _deviceMemoryProperties,
                                                              _config.vulkan.memoryBudget);
            const auto& local = _profiler.memory.local;
            const auto stats = graphMemoryStats();
            _memoryManager.sample(local.budget, local.usage, stats.resident);
            updateCeilings(stats.active);
            _nextMemoryUpdate = glfwGetTime() + .5;
        }

        // Called after touching this frame's image bindings and selecting its
        // buffer set, before allocating any missing command memory.
        void balanceGraphMemory(VkDeviceSize pending)
        {
            const auto stats = graphMemoryStats();
            auto resident = stats.resident;
            auto active = stats.active;
            resident.buffers += pending;
            active.buffers += pending;
            updateCeilings(active);
            if (!_memoryManager.pressure(resident) || resident == active)
                return;

            std::vector<GraphImageBudget::Entry> idle;
            if (resident.images > active.images)
                idle = _scratchPool.idle(_graphTimeline);
            size_t index = 0;
            using Pool = GraphMemoryManager::Pool;
            while (_memoryManager.pressure(resident))
            {
                const auto image = index < idle.size() ? idle[index].lastUse : UINT64_MAX;
                const auto buffer = _commandPools.oldest();
                const auto pool = _memoryManager.next(resident, image, buffer);
                if (pool == Pool::None)
                    break;
                // Drop host keys once before the driver can recycle any handle.
                if (stats.evictions == _graphEvictions && heaps)
                    heaps->invalidate();

                if (pool == Pool::Images)
                {
                    const auto& entry = idle[index++];
                    _scratchPool.release(entry);
                    _profiler.memory.targets -= entry.bytes;
                    _scratchResident -= entry.bytes;
                    resident.images = _scratchResident;
                    _scratchFreed += entry.bytes;
                    _graphFreed += entry.bytes;
                    ++_scratchEvictions;
                    std::printf("Bistro image eviction | heap=%zu bytes=%llu last=%llu completed=%llu issued=%llu "
                                "resident=%llu active=%llu limit=%llu\n",
                                entry.heap + 1, entry.bytes, entry.lastUse, _graphTimeline.completed, _graphTimeline.issued,
                                _scratchResident, active.images, _scratchLimit);
                }
                else
                {
                    const auto bytes = _commandPools.releaseOldest();
                    resident.buffers -= bytes;
                    _graphFreed += bytes;
                    std::printf("Bistro buffer eviction | bytes=%llu last=%llu resident=%llu active=%llu limit=%llu\n",
                                bytes, buffer, resident.buffers - pending, active.buffers - pending, _commandLimit);
                }
                ++_graphEvictions;
            }
        }

        void sampleGraphMemory(const GraphMemoryManager::Stats& stats)
        {
            using Pool = GraphMemoryProfiler::Pool;
            using State = GraphMemoryProfiler::State;
            _memoryProfile.sample(_graphTimeline.issued, stats, [&](auto& blocks)
            {
                if (_optimizeScratch)
                    _scratchPool.visitHeaps([&](uint64_t id, VkDeviceSize bytes, uint64_t last, size_t heap, size_t regions)
                    {
                        const auto state = last == _graphTimeline.issued ? State::Active :
                                           last > _graphTimeline.completed ? State::Pending : State::Cached;
                        blocks.push_back({Pool::Images, id, bytes, state, heap + 1, regions,
                                          state == State::Active ? _imageOwners[heap] : nullptr});
                    });

                _commandPools.visitSets([&](uint64_t id, VkDeviceSize bytes, size_t slot, size_t allocations)
                {
                    const auto state = slot == SIZE_MAX ? State::Cached : State::Active;
                    blocks.push_back({Pool::Buffers, id, bytes, state, slot, allocations,
                                      slot < _bufferOwners.size() ? _bufferOwners[slot] : nullptr});
                });
            }, {_renderExtent.width, _renderExtent.height, frameCount(),
                Bistro::submissionName(_submission), Bistro::shadingName(_shading),
                aoModes[_pbr ? _aoMode : 0], bloomModes[size_t(activeBloom())],
                unsigned(useDepthOfField()) | (unsigned(useMotionBlur()) << 1) | (unsigned(useSSR()) << 2) |
                (unsigned(useSSGI()) << 3) | (unsigned(useAutoExposure()) << 4)});
        }

        void printGraphMemoryProfile() const
        {
            if (!_memoryProfile.size())
                return;
            const auto& totals = _memoryProfile.totals();
            const auto& last = _memoryProfile.latest();
            VkDeviceSize resident{}, active{};
            for (const auto& block : *last.blocks)
            {
                resident += block.bytes;
                if (block.state == GraphMemoryProfiler::State::Active)
                    active += block.bytes;
            }
            std::printf("Bistro graph profile | frames=%llu history=%zu maps=%llu events=%zu peak=%llu "
                        "allocations=%llu allocated=%llu evictions=%llu evicted=%llu reset=%llu reuses=%llu "
                        "blocks=%zu resident=%llu active=%llu\n",
                        totals.frames, _memoryProfile.size(), totals.maps, _memoryProfile.events().size(), totals.peak,
                        totals.allocations, totals.allocated, totals.evictions, totals.evicted, totals.reset, totals.reuses,
                        last.blocks->size(), resident, active);
        }

        void reportGraphMemory()
        {
            const auto stats = graphMemoryStats();
            sampleGraphMemory(stats);
            if (_lastMemory == stats)
                return;
            _lastMemory = stats;
            const auto resident = stats.resident.total();
            _graphPeak = std::max(_graphPeak, resident);
            std::printf("Bistro graph memory %s | frame=%llu limit=%llu resident=%llu active=%llu "
                        "images=%llu buffers=%llu imageActive=%llu bufferActive=%llu peak=%llu "
                        "over=%llu evicted=%zu freed=%llu\n",
                        _memoryManager.graph.mode(), _graphTimeline.issued, stats.limit, resident, stats.active.total(),
                        stats.resident.images, stats.resident.buffers, stats.active.images, stats.active.buffers, _graphPeak,
                        resident - std::min(resident, stats.limit), stats.evictions, stats.freed);
        }

        void graphMemoryPanel()
        {
            const auto stats = graphMemoryStats();
            const auto resident = stats.resident.total();
            using Bistro::VideoMemory;
            if (stats.limit == UINT64_MAX)
                ImGui::TextDisabled("Graph memory |   %.2f MiB   Independent budgets", VideoMemory::mib(resident));
            else
                ImGui::TextDisabled("Graph memory |   %.2f / %.2f MiB   %s   %zu evicted",
                                    VideoMemory::mib(resident), VideoMemory::mib(stats.limit),
                                    _memoryManager.graph.mode(), stats.evictions);
            const bool hovered = ImGui::IsItemHovered();
            ImGui::SameLine();
            if (ImGui::SmallButton("Profile  Ctrl+U"))
                _memoryPanel.visible = !_memoryPanel.visible;
            if (!hovered)
                return;
            ImGui::BeginTooltip();
            ImGui::Text("              Active       Resident");
            ImGui::Text("Images    %8.2f MiB   %8.2f MiB",
                        VideoMemory::mib(stats.active.images), VideoMemory::mib(stats.resident.images));
            ImGui::Text("Buffers   %8.2f MiB   %8.2f MiB",
                        VideoMemory::mib(stats.active.buffers), VideoMemory::mib(stats.resident.buffers));
            ImGui::Text("Frame peak %.2f MiB   Freed %.2f MiB", VideoMemory::mib(_graphPeak), VideoMemory::mib(stats.freed));
            if (resident > stats.limit)
                ImGui::Text("Over by %.2f MiB. Active, in-flight or overridden pools are protected.",
                            VideoMemory::mib(resident - stats.limit));
            else if (stats.limit != UINT64_MAX)
                ImGui::TextUnformatted("Automatic pools can borrow unused space. Their ceilings overlap.");
            ImGui::EndTooltip();
        }

        void onFrameComplete(RenderStats& frame, std::span<const double> intervals) override
        {
            _graphTimeline.complete(_frameIndex);
            const bool monitor = _memoryManager.graph.automatic ||
                                 (_memoryManager.graph.bytes == UINT64_MAX && (_memoryManager.images.automatic || _memoryManager.buffers.automatic));
            if (monitor && _config.vulkan.memoryBudget && glfwGetTime() >= _nextMemoryUpdate)
                refreshMemory();
            auto& meter = _exposureSlots[_frameIndex];
            if (meter.pending)
            {
                // Only telemetry crosses to the host, after this frame slot's fence.
                _meterReading = meter.result.front();
                if (_traceExposure && _pending[_frameIndex])
                    std::printf("Bistro meter %u | EV %.6f | target %.6f | logL %.6f\n", meter.frame,
                                _meterReading->y, _meterReading->z, _meterReading->w);
                meter.pending = false;
            }
            using Completion = Bistro::RayScene::Completion;
            const auto completed = _rays ? _rays->complete(_frameIndex) : Completion::None;
            // Completed AS builds can release temporary storage buffers. Vulkan may recycle handles.
            if (heaps && completed != Completion::None)
                heaps->invalidate();
            if (completed == Completion::Compact)
                _profiler.memory.lighting -= _rays->savedBytes;
            Bistro::CullLayout profile{};
            // Complete the same slot that was submitted, even if the UI has since changed the mode.
            if (!_indirectFrames.empty())
            {
                auto& slot = _indirectFrames[_frameIndex];
                if (slot.pending)
                {
                    profile = slot.profile;
                    const auto parts = slot.byMaterial ? _groups.size() : _primitives.size();
                    const auto batches = slot.meshlets ? _batchMaterials.size() : _groups.size();
                    std::span<const Bistro::GroupSummary> early;
                    if (slot.temporal)
                        early = slot.earlyResults.first(batches);
                    std::span<const uint32_t> materials;
                    if (slot.meshlets)
                        materials = _batchMaterials;
                    auto camera =
                        Bistro::resolveIndirect(frame, slot.results.first(batches), slot.byMaterial, parts,
                                                slot.compact, early, materials, slot.meshShader);
                    if (slot.taskShader)
                        Bistro::resolveCones(frame, camera, slot.meshResults[0].cones);
                    if (slot.triangleStats)
                        slot.meshResults[0].resolvePrimitives(camera);
                    if (slot.hiz)
                        Bistro::resolveDepth(frame, camera, slot.earlyResults.first(batches));
                    if (auto& pending = _pending[_frameIndex])
                    {
                        if (slot.meshQueryCount)
                            _meshQueries.read(_device, _frameIndex, slot.meshQueryCount, camera);
                        camera.draws = pending->draws;
                        *pending = camera;
                    }
                    slot.pending = false;
                }
            }
            // Attribute timings to the scale used to record this slot, including preview.
            _drs.complete(_resolutionSlots[_frameIndex], frame.gpuMs);
            _resolutionSlots[_frameIndex] = {};
            // Ignore slots submitted before a resize or a manual restart.
            if (!_pending[_frameIndex] && !_run.finished)
                return;
            // The UI can switch diagnostic outputs while an earlier slot is still in flight.
            auto layout = _timingSlots[_frameIndex];
            layout.cull = profile;
            const auto passes = layout.intervals();
            // The initial build and optional OMM bake precede the first ray pass.
            // A compact copy is timed separately in a subsequent warmup frame.
            if (completed != Completion::None)
            {
                const bool bake = completed == Completion::Build && _rays->opacity;
                const size_t extra = 1 + size_t(bake);
                const bool startup = intervals.size() == passes + extra + Bistro::PassTimings::startupCount;
                if (startup || intervals.size() == passes + extra)
                {
                    const auto first = startup ? Bistro::PassTimings::startupCount : 0;
                    auto index = first + Bistro::PassTimings::shadows + profile.checkpoints();
                    if (bake)
                    {
                        _rays->opacity->bakeMs = intervals[index++];
                        std::printf("Bistro GPU OMM bake | %.3f ms\n", *_rays->opacity->bakeMs);
                    }
                    if (completed == Completion::Build)
                    {
                        _rays->buildMs = intervals[index];
                        std::printf("Bistro GPU AS build | %.3f ms\n", *_rays->buildMs);
                    }
                    else
                    {
                        _rays->compactMs = intervals[index];
                        std::printf("Bistro GPU %s | %.3f ms\n",
                                    _rays->clusterCount ? "CLAS move + CBLAS + TLAS" : "BLAS copy + TLAS",
                                    *_rays->compactMs);
                    }
                }
                if (startup)
                    _profiler.sample(intervals, passes + extra, layout);
            }
            else
                _profiler.sample(intervals, passes, layout);
            if (_pending[_frameIndex])
            {
                // Report the same starting view for short comparisons, outside the timed interval.
                if (_run.awaitingFirstFrame())
                {
                    const auto& view = *_pending[_frameIndex];
                    if (_measuredTrack)
                        std::puts("Bistro camera run | playback");
                    else if (_fixedCamera)
                    {
                        const auto p = _fixedCamera->Position();
                        std::printf("Bistro camera run | fixed | %.9g %.9g %.9g %.9g %.9g\n",
                                    p.x, p.y, p.z, _fixedCamera->Yaw(), _fixedCamera->Pitch());
                    }
                    else
                        std::puts("Bistro camera run | tour");
                    std::printf("Bistro frustum bounds | %s\n", frustumBoundsName());
                    std::printf("Bistro camera LOD bounds | %s\n", lodBoundsName());
                    std::printf("Bistro initial LOD | %s | %.9g px | %u / %u / %u %s | %u triangles\n",
                                Bistro::submissionName(_submission), cameraPixelBudget(), view.levels[0],
                                view.levels[1], view.levels[2], usesMeshlets() ? "meshlets" : "primitives",
                                view.triangles);
                }
                _run.complete(frame, extent, intervals, *_pending[_frameIndex], layout);
                _pending[_frameIndex].reset();
                if (_run.finished)
                {
                    refreshMemory();
                    _pipelineCache.stats().print("tour");
                    if (heaps)
                    {
                        std::printf("Bistro descriptor heap peak | %u / %u rows\n", heaps->peakRows(),
                                    maxDraws);
                        std::printf("Bistro heap cache | %u binds | %u resource hits | %u UBO hits | "
                                    "%u write calls | %u descriptors\n",
                                    _heapStats.binds, _heapStats.resourceHits, _heapStats.uniformHits,
                                    _heapStats.calls, _heapStats.writes);
                    }
                    std::printf("Bistro visibility tests | frustum %s | Hi-Z %s\n",
                                _run.culling ? "on" : "off", _run.occlusion ? "on" : "off");
                    if (usesMeshlets())
                    {
                        if (_run.temporal)
                            std::printf("Bistro meshlet history %s | %zu bytes written per late pass\n",
                                        _packedHistory ? "packed" : "inline", historyWriteBytes());
                        std::printf("Bistro meshlet culling %s | %.1f / %.1f in frustum | %.0f selected | "
                                    "%.0f outside | %.0f rendered triangles\n",
                                    _run.culling ? "on" : "off", _run.visibleParts, _run.candidates,
                                    _run.visibleTriangles, _run.outsideTriangles, _run.sceneTriangles);
                        std::printf("Bistro LOD %s | %.1f / %.1f / %.1f rendered meshlets | %.2f%% saved\n",
                                    _autoLod ? "auto" : "off", _run.levels[0], _run.levels[1], _run.levels[2],
                                    _run.lodReduction(_totalTriangles));
                    }
                    else
                    {
                        std::printf("Bistro culling | %s %s | %.1f / %zu visible | %.1f scene draws | %.0f scene "
                                    "triangles | %.2f%% rejected\n",
                                    modeName(), _run.culling ? "on" : "off", _run.visibleParts,
                                    cameraParts().size(), _run.sceneDraws, _run.sceneTriangles,
                                    _run.rejectedPercent(_totalTriangles));
                        std::printf("Bistro LOD %s | %.1f / %.1f / %.1f primitives | %.0f -> %.0f triangles | "
                                    "%.2f%% saved\n", _autoLod ? "auto" : "off", _run.levels[0], _run.levels[1],
                                    _run.levels[2], _run.visibleTriangles, _run.sceneTriangles + _run.saved,
                                    _run.lodReduction(_totalTriangles));
                    }
                    std::printf("Bistro camera LOD budget | %.9g px\n", cameraPixelBudget());
                    if (_submission == Submission::HiZ)
                        std::printf("Bistro Hi-Z %s | %.1f hidden | %.0f triangles skipped | %.0f depth "
                                    "triangles | %.0f net saved\n", _run.occlusion ? "on" : "off",
                                    _run.hidden, _run.saved, _run.depthTriangles, _run.saved - _run.depthTriangles);
                    if (_run.temporal)
                        std::printf("Bistro temporal on | %.0f early | %.0f late | %.1f hidden | "
                                    "%.0f triangles skipped\n",
                                    _run.earlyTriangles, _run.sceneTriangles - _run.earlyTriangles,
                                    _run.hidden, _run.saved);
                    else if (_submission == Submission::Temporal || usesMeshlets())
                        std::puts("Bistro temporal off | single pass");
                    if (_submission == Submission::TaskShader)
                    {
                        std::printf("Bistro task payload %s | %u bytes/group | %u lanes\n",
                                    _packedPayload ? "packed" : "wide", taskPayloadBytes(), _taskGroupSize);
                        std::printf("Bistro task compaction %s\n", taskCompaction());
                        std::printf(
                            "Bistro cones %s | %.1f rejected | %.0f triangles skipped | %.1f emitted\n",
                            coneMode(), _run.coneRejected, _run.coneTriangles,
                            _run.levels[0] + _run.levels[1] + _run.levels[2]);
                    }
                    if (usesMeshShader())
                    {
                        std::printf("Bistro meshlet view %s\n", meshletViews[_meshletView]);
                        std::printf("Bistro meshlet fetch %s\n", _nativeFetch ? "native" : "words");
                        if (_meshQueries.enabled && _meshQueries.pool)
                        {
                            const auto& q = _run.meshQueries;
                            std::printf("Bistro mesh queries on | %u samples | %.0f generated | %.0f %s | "
                                        "%.0f late | %u frames differ from visibility\n",
                                        q.frames, q.average(q.first + q.late), q.average(q.first),
                                        _run.temporal ? "early" : "single", q.average(q.late), q.differences);
                        }
                        else
                            std::puts("Bistro mesh queries off");
                        std::printf("Bistro triangle culling %s\n", triangleModes[_triangleMode]);
                        if (_triangleMode == 2)
                        {
                            const auto& [kept, outside, small, back] = _run.primitives;
                            std::printf("Bistro primitives | %.0f kept | %.0f outside | %.0f subpixel | "
                                        "%.0f back-facing | %u mismatched frames\n",
                                        kept, outside, small, back, _run.primitiveMismatches);
                        }
                    }
                    if (_run.occlusion)
                    {
                        std::printf("Bistro pyramid %s | dispatches %u\n", useSpd() ? "spd" : "mips",
                                    useSpd() ? 1u : _targets->pyramid->levels);
                        std::printf("Bistro Hi-Z mip %s\n", hizModes[_hizMode]);
                        std::printf("Bistro Hi-Z bounds | %s\n", hizBoundsNames[_hizBounds]);
                        if (usesMeshlets())
                            std::printf("Bistro occlusion scope %s | parent %.1f meshlets %.0f triangles | "
                                        "fine %.1f meshlets %.0f triangles\n",
                                        occlusionScopes[_occlusionScope], _run.parentHidden, _run.parentSaved,
                                        _run.hidden - _run.parentHidden, _run.saved - _run.parentSaved);
                    }
                    std::printf("Bistro lighting model %s | %u probe levels\n", _pbr ? "pbr" : "legacy",
                                _probe->levels);
                    std::printf("Bistro IBL %s | convolutions %u | LUT builds %u | intensity %.2f\n", useIBL() ? "on" : "off",
                                _iblBuilds, _lutBuilds, useIBL() ? _iblIntensity : 0.f);
                    std::printf("Bistro probes %s | local captures %u\n", probeModes[activeProbeMode()],
                                _localCaptures);
                    std::printf("Bistro SSR %s | distance %.1f\n",
                                useSSR() ? (_ssrMask ? "mask" : "on") : "off", _ssrDistance);
                    if (useSSR())
                        std::printf("Bistro reflection trace %s | spatial filter %s\n",
                                    _stochasticSSR ? "GGX" : "mirror", useTemporalSSR() ? ssrFilterName() : "off");
                    std::printf("Bistro temporal SSR %s | frames since cut %u\n",
                                useTemporalSSR() ? "on" : "off", _ssrFrame);
                    std::printf("Bistro SSGI %s | frames since cut %u | radius %.2f | strength %.2f | cap %.2f\n",
                                useSSGI() ? _gi.name() : "off", _giFrame, _gi.radius, _gi.intensity, _gi.radianceLimit);
                    std::printf("Bistro AO %s | frames since cut %u | radius %.2f | view %s\n",
                                aoModes[_pbr ? _aoMode : 0], _aoFrame, _aoRadius, _aoView ? "on" : "off");
                    std::printf("Bistro motion blur %s | shutter %.1f deg | radius %.1f px | pairs %d\n",
                                useMotionBlur() ? _blur.name() : "off", _blur.angle, _blur.radius, _blur.pairs);
                    std::printf("Bistro DOF %s | focus %.2f m | pupil %.1f mm | radius %.1f px at 1080p\n",
                                !useDepthOfField() ? "off" : _dof.visualize ? "coc" : _dof.names[_dof.preset],
                                _focus, _dof.pupil, _dof.radius);
                    std::printf("Bistro grade %s | LUT builds %u | intensity %.2f\n",
                                useGrading() ? _grade.name() : "off", _grade.builds, _grade.strength);
                    std::printf("Bistro bloom %s | levels %zu | strength %.3f\n", bloomModes[int(activeBloom())],
                                activeBloom() == Bloom::Classic ? classicLevels : _targets->bloom.size(), _glow);
                    std::printf("Bistro exposure %s | multiplier %.4f | EV compensation %.2f\n",
                                useAutoExposure() ? "auto" : "manual",
                                useAutoExposure() && _meterReading ? _meterReading->x : _exposure,
                                useAutoExposure() ? exposureCompensation() : _compensation);
                    std::printf("Bistro clouds %s | noise builds %u\n",
                                Bistro::Weather::cloudModes[useClouds() ? _weather.clouds : 0], _noiseBuilds);
                    std::printf("Bistro wind %s | amplitude %.2f | margin %.3f m\n",
                                useWind() ? "on" : "off", useWind() ? _weather.amplitude() : 0.f, windMargin());
                    std::printf("Bistro droplets %s | density %.2f | refraction %.2f\n",
                                drawDroplets() ? "on" : "off", _dropDensity, _dropRefraction);
                    std::printf("Bistro weather %s | drops %u | shelter %u\n",
                                useWeather() ? Bistro::Weather::modes[_weather.mode] : "off",
                                drawRain() ? Bistro::Weather::drops : 0, useWeather() ? Bistro::Weather::tile : 0);
                    std::printf("Bistro sky %s | LUT builds %u\n",
                                usePhysicalSky() ? skyModes[_skyMode] : "classic", _skyBuilds);
                    std::printf("Bistro god rays %s | cloud shadow %u | builds %u\n",
                                useGodRays() ? "on" : "off", useGodRays() && useClouds() ? cloudShadowSize : 0,
                                _cloudShadowBuilds);
                    std::printf("Bistro volumetrics %s | haze %.2f | falloff %.2f | anisotropy %.2f\n",
                                useVolumetrics() ? volumeModes[volumeView()] : "off", _haze, _fogFalloff, _anisotropy);
                    std::printf("Bistro contacts %s | length %.2f | strength %.2f\n",
                                useContacts() ? (showContacts() ? "mask" : "on") : "off",
                                _contactLength, _contactStrength);
                    std::printf("Bistro AA %s | frames since cut %u | sharpen %.2f\n",
                                useTAA() ? "taa" : "fxaa", _taaFrame, useTAA() ? _taaSharpen : 0.f);
                    std::printf("Bistro POM %s | %u height maps | %u bakes\n",
                                pomModes[_pbr && _heightCount ? _pom : 0], _heightCount, _heightBakes);
                    std::printf("Bistro POM shadows %s\n", usePomShadows() ? "on" : "off");
                    std::printf("Bistro filtering | AF %.2fx requested %u | bias %s effective %.4f\n",
                                materialAnisotropy, _requestedAF, biasModes[_biasMode], mipBias());
                    std::printf("Bistro specular AA %s\n", specularModes[_pbr ? _specularAA : 0]);
                    std::printf("Bistro temporal stability %s\n", useTAA() && _stability ? "on" : "off");
                    std::printf("Bistro TSR %u%% | render %ux%u | output %ux%u\n", renderScale(),
                                _renderExtent.width, _renderExtent.height, extent.width, extent.height);
                    if (_drs.enabled && _taa)
                    {
                        const auto& counts = _drs.frames;
                        std::printf("Bistro DRS %d FPS | budget %.3f ms | frames 100/85/75/67 %u %u %u %u | "
                                    "changes %u | over budget %u/%u\n", _drs.fps, _drs.budget(), counts[0],
                                    counts[1], counts[2], counts[3], _drs.changes, _drs.overBudget, _drs.timed);
                    }
                    std::printf("Bistro motion vectors %s | view %s | sphere %s\n", useMotionVectors() ? "on" : "off",
                                useTAA() && _motionView ? "on" : "off", useMotionVectors() && _motionTest ? "on" : "off");
                    std::printf("Bistro submission %s | %.1f camera calls | %.1f indirect commands\n",
                                Bistro::submissionName(_submission), _run.sceneDraws, _run.indirectCommands);
                    std::printf("Bistro shading %s | %u bytes/pixel | %.2f MiB allocated for G-Buffer\n",
                                Bistro::shadingName(_shading), needsSurfaceData() ? 12u : 0u,
                                Bistro::VideoMemory::mib(_profiler.memory.gbuffer));
                    if (const auto group = Bistro::lightingGroup(_shading))
                    {
                        const auto grid = Bistro::lightingGrid(_renderExtent, _shading);
                        std::printf("Bistro compute lighting | %ux%u local | %ux%u groups | 1 dispatch\n",
                                    group, group, grid.width, grid.height);
                    }
                    std::printf("Bistro shadows %s | AS %.2f MiB | mask %.2f MiB\n",
                                shadowMode(),
                                Bistro::VideoMemory::mib(_rays ? _rays->bytes : 0),
                                Bistro::VideoMemory::mib(_targets->sunMask ? _targets->sunMask->allocationBytes() : 0));
                    std::printf("Bistro local shadows %s | atlas %ux%u | builds %u\n",
                                useLocalShadows() ? (_local.view ? "view" : "on") : "off",
                                _lampAtlas ? _lampAtlas->extent.width : 0, _lampAtlas ? _lampAtlas->extent.height : 0,
                                _local.builds);
                    std::printf("Bistro shadow cache %s | static updates %u %u | resident %.2f MiB\n",
                                useShadowCache() ? "on" : "off", _csm.staticUpdates[0], _csm.staticUpdates[1],
                                _staticCascades ? Bistro::VideoMemory::mib(_staticCascades->allocationBytes()) : 0.);
                    std::printf("Bistro CSM %s | atlas %ux%u | updates %u %u\n",
                                useCSM() ? (_csm.view ? "view" : "on") : "off", _shadow->extent.width,
                                _shadow->extent.height, _csm.updates[0], _csm.updates[1]);
                    if (usePCSS())
                        std::printf("Bistro PCSS | radius %.3f deg | limit %.0f texels\n", _pcssRadius, maxPenumbra);
                    std::printf("Bistro OMM %s\n", _rayEnabled && _rays && _rays->opacity ? "on" : "off");
                    const bool clustered = _rayEnabled && _rays && _rays->clusterCount;
                    std::printf("Bistro CLAS %s\n", clustered ? "on" : "off");
                    std::printf("Bistro BLAS compaction %s\n",
                                _rayEnabled && _rays && !clustered && _rays->savedBytes ? "on" : "off");
                    if (_rayEnabled && _rays)
                    {
                        std::printf("Bistro shadow alpha | %s | %u / %zu opaque groups | %u / %u triangles\n",
                                    Bistro::alphaName(_rays->alpha), _rays->opaqueGroups, _groups.size(),
                                    _rays->opaqueTriangles, _rayLod.triangles);
                        std::printf("Bistro AS tuning | %s | scratch %.2f MiB | AS + OMM %.2f MiB",
                                    Bistro::preferenceName(_buildPreference),
                                    Bistro::VideoMemory::mib(_rays->scratchBytes),
                                    Bistro::VideoMemory::mib(_rays->residentBytes()));
                        if (auto setup = _rays->setupMs())
                            std::printf(" | GPU setup %.3f ms\n", *setup);
                        else
                            std::puts(" | GPU setup N/A");
                    }
                    if (softShadows())
                        std::printf("Bistro denoise | %.2f deg radius | 16 samples max | 5x5 | %.2f MiB extra\n",
                                    _sunRadius, Bistro::VideoMemory::mib(filterBytes()));
                    if (checkerboardShadows())
                    {
                        const auto grid = Bistro::shadowGrid(_renderExtent, true);
                        std::printf("Bistro checkerboard | %ux%u groups/pass | alternating parity | 1 fill\n",
                                    grid.width, grid.height);
                    }
                    _profiler.memory.print();
                    std::fflush(stdout);
                    _panelVisible = true;
                }
            }
            else if (_panelVisible && glfwGetTime() >= _nextMemoryUpdate)
                refreshMemory();
        }

        const std::vector<Bistro::Part>& cameraParts() const
        {
            return _byMaterial && !usesMeshlets() ? _groups : _primitives;
        }

        const char* meshletOrderName() const
        {
            return _meshletOrder == Bistro::MeshletOrder::Level1 ? "level1" : "scan";
        }

        const char* lodGenerationName() const
        {
            return _lodGeneration == Geometry::LodGeneration::Progressive ? "progressive" : "independent";
        }

        const char* lodErrorName() const
        {
            return _lodError == Geometry::LodErrorMode::Clamped ? "clamped" : "standard";
        }

        const char* modeName() const
        {
            return _byMaterial ? "Material groups" : "Primitives";
        }

        void toggleCamera()
        {
            const float cursor = _preview * std::size(shots);
            const auto& shot = shots[size_t(cursor)];
            _viewpoint.toggle(mix(shot.from, shot.to, fract(cursor)), shot.focus);
            resetHistory();
        }

        void restoreCamera()
        {
            if (_viewpoint.load())
                resetHistory();
            else
                _panelVisible = true;
        }

        bool useIBL() const
        {
            return _pbr && _ibl;
        }

        int activeProbeMode() const
        {
            return useIBL() ? _probeMode : 0;
        }

        void changeIBL()
        {
            // Reuse the filtered probe when switching back to IBL on the same captured street.
            if ((useIBL() && !_iblReady) || (activeProbeMode() && !_localReady))
                _lightingReady = false;
            restart();
        }

        void changeLighting()
        {
            // The probe contains shaded surfaces. Rebuild it before starting a fresh tour.
            _lightingReady = false;
            restart();
        }

        void changeAA()
        {
            // RasterLesson recreates the targets after controls and before recording.
            // Keep the selected scale while FXAA temporarily restores native rendering.
            if (_tsr || _drs.enabled)
                targetsDirty = true;
            else
                restart();
        }

        void update(float dt) override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F1, false))
                _panelVisible = !_panelVisible;
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                restart();
            const auto& io = ImGui::GetIO();
            if (io.KeyCtrl && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_U, false))
                _memoryPanel.visible = !_memoryPanel.visible;
            const bool shortcuts = !io.WantTextInput && !io.KeyAlt && !io.KeyCtrl && !ImGui::IsAnyItemActive();
            // Visual tests have no keyboard. Replay the same controls after eight
            // submissions per setting, independent of CPU speed and preview time.
            Effect effect = Effect::None;
            if (!_effectReplay.empty() && _run.submitted == 8)
            {
                effect = _effectReplay.front();
                _effectReplay.pop_front();
                if (!_indirectFrames.empty() && (effect == Effect::Direct || effect == Effect::Mdi || effect == Effect::Restore))
                {
                    if (!_replaySubmission)
                        _replaySubmission = _submission;
                    selectSubmission(effect == Effect::Direct ? Submission::Direct :
                                     effect == Effect::Mdi ? Submission::Mdi : *_replaySubmission);
                }
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_B, false))
            {
                _pbr = !_pbr;
                changeLighting();
            }
            _previewDelta = std::clamp(dt, 0.f, .25f);
            if (useCameraEffects() && (effect == Effect::Blur || (shortcuts && ImGui::IsKeyPressed(ImGuiKey_Comma, false))))
            {
                if (io.KeyShift)
                    _blur.select((_blur.preset + 1) % IM_ARRAYSIZE(_blur.names));
                else
                    _blur.enabled = !_blur.enabled;
                restart();
            }
            if (shortcuts && useCameraEffects() && ImGui::IsKeyPressed(ImGuiKey_Period, false))
            {
                if (io.KeyShift)
                    _dof.select((_dof.preset + 1) % IM_ARRAYSIZE(_dof.names));
                else
                    _dof.enabled = !_dof.enabled;
                restart();
            }
            if (shortcuts && _gradeLut && useCameraEffects() && ImGui::IsKeyPressed(ImGuiKey_Tab, false))
            {
                if (io.KeyShift)
                {
                    _grade.enabled = true;
                    _grade.select((_grade.preset + 1) % IM_ARRAYSIZE(_grade.names));
                }
                else
                    _grade.enabled = !_grade.enabled;
                restart();
            }
            if (useCameraEffects() && (effect == Effect::Bloom || (shortcuts && ImGui::IsKeyPressed(ImGuiKey_Enter, false))))
            {
                _bloomMode = Bloom((size_t(_bloomMode) + 1) % std::size(bloomModes));
                restart();
            }
            if (shortcuts && _pbr && _exposureHistory && ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
            {
                _autoExposure = !_autoExposure;
                restart();
            }
            if (shortcuts && usePhysicalSky() && ImGui::IsKeyPressed(ImGuiKey_Slash, false))
            {
                _weather.clouds = (_weather.clouds + 1) % IM_ARRAYSIZE(Bistro::Weather::cloudModes);
                changeLighting();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_Insert, false))
            {
                _weather.wind = !_weather.wind;
                restart();
            }
            if (shortcuts && drawRain() && ImGui::IsKeyPressed(ImGuiKey_GraveAccent, false))
            {
                _droplets = !_droplets;
                restart();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_F12, false))
            {
                _weather.mode = (_weather.mode + 1) % IM_ARRAYSIZE(Bistro::Weather::modes);
                changeLighting();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_F11, false))
            {
                _skyMode = night() ? 0 : 2;
                _physicalSky = true;
                changeLighting();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_Space, false))
            {
                if (io.KeyShift)
                {
                    _physicalSky = true;
                    _skyMode = _skyMode == 1 ? 0 : 1;
                }
                else
                    _physicalSky = !_physicalSky;
                changeLighting();
            }
            if (shortcuts && _pbr && _maxLightGroup && ImGui::IsKeyPressed(ImGuiKey_I, false))
            {
                _ibl = !_ibl;
                changeIBL();
            }
            if (shortcuts && useIBL() && ImGui::IsKeyPressed(ImGuiKey_R, false))
            {
                _probeMode = (_probeMode + 1) % int(std::size(probeModes));
                changeIBL();
            }
            if (shortcuts && useIBL() && _canDepthPyramid && ImGui::IsKeyPressed(ImGuiKey_T, false))
            {
                _ssr = !_ssr;
                _ssrMask = false;
                restart();
            }
            if (shortcuts && _pbr && _heightCount && _pom && ImGui::IsKeyPressed(ImGuiKey_8, false))
            {
                _pomShadows = !_pomShadows;
                restart();
            }
            if (shortcuts && _pbr && _heightCount && ImGui::IsKeyPressed(ImGuiKey_9, false))
            {
                _pom = _pom ? 0 : 2;
                restart();
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_F7, false))
            {
                _biasMode = (_biasMode + 1) % IM_ARRAYSIZE(biasModes);
                restart();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_PageDown, false))
            {
                _specularAA = _specularAA ? _specularAA - 1 : 2;
                changeLighting();
            }
            if (shortcuts && useTAA() && ImGui::IsKeyPressed(ImGuiKey_PageUp, false))
            {
                _stability = !_stability;
                restart();
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_Home, false))
            {
                _tsr = _taa ? (_activeLevel + 1) % int(Resolution::scales.size()) : 1;
                _drs.enabled = false;
                _taa = true;
                targetsDirty = true;
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_End, false))
            {
                _drs.enabled = !_taa || !_drs.enabled;
                _taa = true;
                targetsDirty = true;
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_Y, false))
            {
                _taa = !_taa;
                changeAA();
            }
            if (shortcuts && useTAA() && ImGui::IsKeyPressed(ImGuiKey_U, false))
                _motionView = !_motionView;
            if (shortcuts && useVolumetrics() && ImGui::IsKeyPressed(ImGuiKey_Semicolon, false))
            {
                _godRays = !_godRays;
                restart();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_F, false))
            {
                if (io.KeyShift && useVolumetrics())
                {
                    selectVolumeView((volumeView() + 1) % int(std::size(volumeModes)));
                    if (!_run.finished)
                        restart();
                }
                else if (!io.KeyShift)
                {
                    _volumetrics = !_volumetrics;
                    _volumeView = 0;
                    restart();
                }
            }
            if (shortcuts && _pbr && _allowLampMaps)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Backslash, false))
                {
                    _local.enabled = !_local.enabled;
                    _local.view = false;
                    changeLighting();
                }
                if (_local.enabled && ImGui::IsKeyPressed(ImGuiKey_Apostrophe, false))
                {
                    _local.view = !_local.view;
                    changeShadowView(_local.view, _csm.view);
                }
            }
            if (shortcuts && _pbr && !_rayEnabled && _shadow->extent.width > shadowSize)
            {
                if (useCSM() && useWind() && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                {
                    _csm.cache = !_csm.cache;
                    restart();
                }
                if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false))
                {
                    _csm.enabled = !_csm.enabled;
                    _csm.view = false;
                    restart();
                }
                if (ImGui::IsKeyPressed(ImGuiKey_RightBracket, false))
                {
                    _csm.enabled = true;
                    _csm.view = !_csm.view;
                    changeShadowView(_csm.view, _local.view);
                }
            }
            if (shortcuts && _pbr && !_rayEnabled && ImGui::IsKeyPressed(ImGuiKey_Equal, false))
            {
                _pcss = !_pcss;
                restart();
            }
            if (shortcuts && _pbr && !_rayEnabled && ImGui::IsKeyPressed(ImGuiKey_X, false))
            {
                _contacts = !_contacts;
                _contactView = false;
                restart();
            }
            if (shortcuts && useContacts() && ImGui::IsKeyPressed(ImGuiKey_Z, false))
            {
                _contactView = !_contactView;
                _aoView = _ssrMask = false;
                if (!_run.finished)
                    restart();
            }
            if (shortcuts && _pbr && ImGui::IsKeyPressed(ImGuiKey_Minus, false))
            {
                if (io.KeyShift)
                {
                    _gi.enabled = true;
                    _gi.view = !_gi.view;
                    if (_gi.view)
                    {
                        selectVolumeView(0);
                        _dof.visualize = false;
                    }
                }
                else
                {
                    _gi.enabled = !_gi.enabled;
                    _gi.view = false;
                }
                restart();
            }
            if (_pbr && (effect == Effect::AO || (shortcuts && ImGui::IsKeyPressed(ImGuiKey_G, false))))
            {
                _aoMode = (_aoMode + 1) % int(std::size(aoModes));
                restart();
            }
            if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_J, false))
            {
                _aoView = !_aoView;
                _contactView = _ssrMask = false;
                if (!_run.finished)
                    restart();
            }
            if (shortcuts && useSSR() && ImGui::IsKeyPressed(ImGuiKey_N, false))
            {
                _temporalSSR = !_temporalSSR;
                restart();
            }
            if (shortcuts && useSSR() && ImGui::IsKeyPressed(ImGuiKey_V, false))
            {
                _ssrMask = !_ssrMask;
                _contactView = _aoView = false;
                if (!_run.finished)
                    restart();
            }
            if (shortcuts && _stats.queue.frustumCulling)
            {
                const bool frustum = ImGui::IsKeyPressed(ImGuiKey_C, false);
                const bool occlusion = supportsOcclusion() && ImGui::IsKeyPressed(ImGuiKey_O, false);
                if (frustum)
                    _frustumEnabled = !_frustumEnabled;
                if (occlusion)
                    _occlusionEnabled = !_occlusionEnabled;
                const bool temporalMeshlets = usesMeshlets() && _occlusionEnabled;
                const bool scope = temporalMeshlets && ImGui::IsKeyPressed(ImGuiKey_K, false);
                if (scope)
                    _occlusionScope = (_occlusionScope + 1) % IM_ARRAYSIZE(occlusionScopes);
                const bool history = temporalMeshlets && ImGui::IsKeyPressed(ImGuiKey_H, false);
                if (history)
                    _packedHistory = !_packedHistory;
                if (frustum || occlusion || scope || history)
                    restart();
            }
            // Niagara's number-row shortcuts select 1, 2, ... 512 pixels.
            if (_autoLod && shortcuts)
            {
                for (int step = 0; step < 10; ++step)
                {
                    const float pixels = float(1u << step);
                    if (_lodPixels != pixels && ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_0 + step), false))
                    {
                        _lodPixels = pixels;
                        restart();
                        break;
                    }
                }
            }
            if (!_run.finished || _cameraRecorder.playing())
                return;

            if (shortcuts)
            {
                if (usesMeshShader() && ImGui::IsKeyPressed(ImGuiKey_M, false))
                    setMeshletView((_meshletView + 1) % IM_ARRAYSIZE(meshletViews));
                if (ImGui::IsKeyPressed(ImGuiKey_F4, false))
                    toggleCamera();
                if (ImGui::IsKeyPressed(ImGuiKey_L, false))
                    restoreCamera();
                if (_viewpoint.active && ImGui::IsKeyPressed(ImGuiKey_P, false))
                    _viewpoint.save();
            }
            if (_viewpoint.active)
            {
                const bool rotate = getMouseButtons()[GLFW_MOUSE_BUTTON_RIGHT];
                _viewpoint.move(getKeys(), dt, rotate ? getXChange() : 0.f, rotate ? getYChange() : 0.f);
            }
            else if (!_paused)
                _preview = fract(_preview + dt / 32.f);
        }

        void setMeshletView(int view)
        {
            _meshletView = view;
            _inspect = 0;
            std::printf("Bistro preview meshlet view %s\n", meshletViews[view]);
            std::fflush(stdout);
        }

        void selectSubmission(Submission mode)
        {
            _submission = mode;
            if (!usesMeshShader())
                _meshletView = 0;
            restart();
        }

        void benchmarkButton(Submission mode, const char* label)
        {
            if (_submission != mode && ImGui::Button(label))
                selectSubmission(mode);
        }

        void discardRayScene()
        {
            if (!_rays)
                return;
            // The cached ray pipeline uses the layout owned by this scene's table.
            if (auto kernel = kernels.find(rayKernel()); kernel != kernels.end())
            {
                _pipelineCache.release(kernel->second);
                kernels.erase(kernel);
            }
            _profiler.memory.lighting -= _rays->residentBytes();
            if (heaps)
                heaps->invalidate();
            _rays.reset();
        }

        const TextureTable* computeTable(const std::string& name) const override
        {
            return _rays && name == rayKernel() ? &_rays->table : nullptr;
        }

        void shadersReloaded(const std::set<std::string>& changed, const PipelineStats& before) override
        {
            if (changed.contains("BistroGrade.comp"))
                _grade.dirty = true;
            if (changed.contains("BistroBRDF.comp"))
                _lutReady = false;
            if (affected(_shadowBake.program, changed))
                _shadowCenter.reset();
            if (affected(_heightBake.program, changed))
                _heightReady = false;
            if (affected(_noiseBake.program, changed))
                _noiseReady = _lightingReady = false;
            if (affected(_skyBake.program, changed))
                _skySunY.reset();
            if (affected(_sunPass.program, changed))
                _local.ready = false;
            if (affected(_skyBake.program, changed) || affected(_sky.program, changed) || affected(_capture.program, changed) ||
                affected(_sunPass.program, changed) || changed.contains("BistroIBL.comp") ||
                changed.contains("BistroBRDF.comp"))
                _lightingReady = false;
            for (const auto& name : changed)
            {
                if (name.starts_with("BistroRayPositions") || name.starts_with("BistroOpacity"))
                {
                    discardRayScene();
                    break;
                }
            }
            const auto& after = _pipelineCache.stats();
            _lastReload = PipelineStats{after.graphics - before.graphics, after.compute - before.compute};
            _lastReload->print("reload");
            restart();
        }

        void drawPipelineStats() const
        {
            if (!ImGui::TreeNode("Pipeline creation"))
                return;

            ImGui::Text("Cache %s   |   loaded %.1f KiB   |   init %.2f ms",
                        _pipelineCache.mode(), double(_pipelineCache.loadedBytes()) / 1024, _pipelineCache.initMs());
            auto row = [](const char* name, const PipelineMetrics& m)
            {
                ImGui::Text("%s   %u created   |   CPU %.3f ms", name, m.count, m.cpuMs);
                if (m.valid)
                    ImGui::Text("  Driver %.3f ms   |   cache hits %u / %u valid", m.driverMs, m.hits, m.valid);
                else if (m.count)
                    ImGui::TextDisabled("  No valid driver feedback");
            };
            ImGui::TextDisabled("Session totals, excluding ImGui   |   feedback %s",
                                _pipelineCache.feedback() ? "on" : "off");
            row("Graphics", _pipelineCache.stats().graphics);
            row("Compute", _pipelineCache.stats().compute);
            if (_lastReload)
            {
                ImGui::TextDisabled("Last shader reload");
                row("Graphics", _lastReload->graphics);
                row("Compute", _lastReload->compute);
            }
            ImGui::TreePop();
        }

        void showShaderError() override { _panelVisible = true; }

        Result<> drawGui() override
        {
            _memoryPanel.draw(_memoryProfile);
            if (!_panelVisible)
                return {};
            ImGui::SetNextWindowPos({24, 24}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints({360, 0}, {FLT_MAX, std::max(160.f, float(height()) - 48.f)});
            ImGui::SetNextWindowBgAlpha(.97f);
            if (ImGui::Begin("GfxBenchmark  /  Bistro", &_panelVisible, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::Text("%d x %d   |   %u frames in flight", width(), height(), frameCount());
                if (_performanceProfile)
                    ImGui::TextDisabled("Performance preset   |   %s / %s",
                                        Bistro::submissionName(_submission), Bistro::shadingName(_shading));
                ImGui::TextDisabled("Barriers   |   %s",
                                    batchBarriers ? "Batched" : imageBarriers == BarrierMode::FragmentCompute ? "Scoped" : "Broad");
                if (_optimizeScratch || (_poolCommands && !_indirectFrames.empty()))
                    graphMemoryPanel();
                if (_targets && _planScratch)
                    scratchPanel();
                else if (_targets && useGTAO())
                {
                    if (_targets->sharedAO())
                        ImGui::TextDisabled("Transient images   |   GTAO + atmosphere share %.2f MiB",
                                            Bistro::VideoMemory::mib(_targets->air->allocationBytes()));
                    else
                        ImGui::TextDisabled("Transient images   |   Independent GTAO + atmosphere");
                }
                if (_targets && _compiledGraph && _rayEnabled)
                {
                    const auto& usage = _targets->lightingUsage;
                    ImGui::TextDisabled("Graph pool   |   Images %zu   Blocks %zu   Saved %.2f MiB",
                                        usage.images, usage.allocations, Bistro::VideoMemory::mib(usage.saved));
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::BeginTooltip();
                        for (const auto& slot : _unified ? _framePlan.transients : _lightingPlan.transients)
                        {
                            for (auto id : {slot.owner, slot.alias})
                            {
                                if (id == SIZE_MAX)
                                    continue;
                                const auto range = [id](const auto& plan)
                                {
                                    const auto& life = plan.intervals[id];
                                    return std::pair{life.first + 1, life.last + 1};
                                };
                                const auto [first, last] = _unified ? range(_framePlan) : range(_lightingPlan);
                                ImGui::Text("%s   passes %zu..%zu   %ux%u", id == LightingGraph::Raw ?
                                            "Sun mask" : "Filtered shadow", first, last,
                                            slot.extent.width, slot.extent.height);
                            }
                        }
                        ImGui::EndTooltip();
                    }
                }
                if (_subresources)
                    ImGui::TextDisabled("Subresources   |   %zu faces   %zu depth mips   %s", _probePlan.steps.size(),
                                        _autoLayouts && _targets && _targets->pyramid ? size_t(_targets->pyramid->levels) :
                                        _pyramidPlan.steps.size(), usesMeshShader() ? "Mesh ranges" : "");
                frameGraphPanel();
                cullingGraphPanel();
                lightingGraphPanel();
                bloomGraphPanel();
                drawPipelineStats();
                if (!_reload.status.empty())
                {
                    ImGui::PushTextWrapPos(420.f);
                    ImGui::TextColored(_reload.failed ? ImVec4(1, .4f, .3f, 1) : ImVec4(.6f, .9f, .7f, 1),
                                       "Shaders: %s", _reload.status.c_str());
                    ImGui::PopTextWrapPos();
                }
                if (_run.finished)
                {
                    ImGui::TextColored({1.f, .78f, .38f, 1.f}, "%.1f FPS   /   %u frames", _run.fps,
                                       _run.samples);
                    if (_run.queries)
                        ImGui::Text("GPU %.2f ms    P95 %.2f    P99 %.2f", _run.gpu, _run.percentile(95),
                                    _run.percentile(99));
                    ImGui::Text("CPU record %.2f ms   |   %.0f draws", _run.cpu, _run.draws);
                    ImGui::Text("Measured view   %s", _measuredTrack ? "Playback" : _fixedCamera ? "Fixed" : "Tour");
                    ImGui::BeginDisabled(_cameraRecorder.playing());
                    if (ImGui::Button(_viewpoint.active ? "F4   Return to tour" : "F4   Free camera"))
                        toggleCamera();
                    ImGui::SameLine();
                    if (ImGui::Button("L   Load view"))
                        restoreCamera();
                    if (_viewpoint.active)
                    {
                        ImGui::SameLine();
                        if (ImGui::Button("P   Save view"))
                            _viewpoint.save();
                        const auto eye = _viewpoint.camera.Position();
                        ImGui::Text("Eye %.2f %.2f %.2f   Yaw %.1f   Pitch %.1f", eye.x, eye.y, eye.z,
                                    _viewpoint.camera.Yaw(), _viewpoint.camera.Pitch());
                        ImGui::TextDisabled("WASD move   Q/E down/up   Shift boost   RMB look");
                    }
                    else
                    {
                        ImGui::Checkbox("Pause camera", &_paused);
                        if (ImGui::SliderFloat("Tour", &_preview, 0.f, .99999f))
                            resetHistory();
                    }
                    ImGui::EndDisabled();
                    if (_viewpoint.status)
                        ImGui::Text("Camera: %s", _viewpoint.status);
                    ImGui::Text("Measured culling   Frustum %s   Hi-Z %s",
                                _run.culling ? "on" : "off", _run.occlusion ? "on" : "off");
                    ImGui::BeginDisabled(!_stats.queue.frustumCulling);
                    if (ImGui::Checkbox("C   Frustum culling", &_frustumEnabled))
                        restart();
                    if (supportsOcclusion())
                    {
                        ImGui::SameLine();
                        if (ImGui::Checkbox("O   Hi-Z occlusion", &_occlusionEnabled))
                            restart();
                    }
                    if (usesMeshlets())
                    {
                        ImGui::BeginDisabled(!_occlusionEnabled);
                        if (ImGui::Combo("K   Hi-Z scope", &_occlusionScope, occlusionScopes,
                                         IM_ARRAYSIZE(occlusionScopes)))
                            restart();
                        if (ImGui::Checkbox("H   Packed meshlet history", &_packedHistory))
                            restart();
                        ImGui::TextDisabled("History writes per late pass   %.1f KiB", historyWriteBytes() / 1024.);
                        ImGui::EndDisabled();
                    }
                    ImGui::EndDisabled();
                    if (_submission != Submission::Direct &&
                        ImGui::Checkbox("GPU culling profiler", &_profileCulling))
                        restart();
                    if (_rayEnabled && ImGui::Checkbox("GPU shadow profiler", &_profileShadows))
                        restart();
                    bool rebuild = false;
                    if (_rayEnabled)
                    {
                        ImGui::TextUnformatted("AS hint");
                        for (auto mode : {Bistro::BuildPreference::Trace, Bistro::BuildPreference::Driver,
                                          Bistro::BuildPreference::Build})
                        {
                            ImGui::SameLine();
                            if (ImGui::RadioButton(Bistro::preferenceName(mode), mode == _buildPreference) &&
                                mode != _buildPreference)
                            {
                                _buildPreference = mode;
                                rebuild = true;
                            }
                        }
                        const bool micromaps = _omm && !_clas;
                        ImGui::BeginDisabled(micromaps);
                        ImGui::TextUnformatted("Ray alpha");
                        for (auto mode : {Bistro::ShadowAlpha::Alpha, Bistro::ShadowAlpha::Mixed,
                                          Bistro::ShadowAlpha::Opaque})
                        {
                            ImGui::SameLine();
                            if (ImGui::RadioButton(Bistro::alphaName(mode), mode == _shadowAlpha) &&
                                mode != _shadowAlpha)
                            {
                                _shadowAlpha = mode;
                                rebuild = true;
                            }
                        }
                        ImGui::EndDisabled();
                        if (micromaps)
                            ImGui::TextDisabled("OMM active, alpha test for unknown hits");
                        else if (_shadowAlpha == Bistro::ShadowAlpha::Opaque)
                            ImGui::TextDisabled("Skips all cutout casters");
                    }
                    const bool clusters = usesMeshlets();
                    if (clusters)
                        ImGui::Text("Meshlets   %.1f / %.1f in frustum", _run.visibleParts, _run.candidates);
                    else
                        ImGui::Text("%s   %.1f / %zu visible", modeName(), _run.visibleParts,
                                    cameraParts().size());
                    ImGui::Text("%.3f M triangles   %.1f%% frustum culled", _run.sceneTriangles / 1e6,
                                _run.rejectedPercent(_totalTriangles));
                    ImGui::Text("LOD 0 / 1 / 2   %.0f / %.0f / %.0f", _run.levels[0], _run.levels[1],
                                _run.levels[2]);
                    ImGui::Text("LOD saved %.1f%%", _run.lodReduction(_totalTriangles));
                    if (_run.occlusion)
                        ImGui::Text("Hi-Z   %.1f hidden   |   %.0f tris skipped", _run.hidden, _run.saved);
                    if (_run.occlusion && clusters)
                    {
                        ImGui::Text("By parent   %.1f meshlets   %.0f tris", _run.parentHidden, _run.parentSaved);
                        ImGui::Text("By meshlet  %.1f meshlets   %.0f tris", _run.hidden - _run.parentHidden,
                                    _run.saved - _run.parentSaved);
                    }
                    if (_run.temporal)
                        ImGui::Text("Early %.0f tris   |   Late %.0f tris", _run.earlyTriangles,
                                    _run.sceneTriangles - _run.earlyTriangles);
                    if (_run.occlusion && _submission == Submission::HiZ)
                        ImGui::Text("Depth pass %.0f tris   |   Net %.0f", _run.depthTriangles,
                                    _run.saved - _run.depthTriangles);
                    if (_submission != Submission::Direct)
                        ImGui::Text("Commands %.1f   |   Camera calls %.1f", _run.indirectCommands,
                                    _run.sceneDraws);
                    if (ImGui::Button(usesGBuffer() ? "Benchmark forward" : "Benchmark deferred"))
                    {
                        _shading = usesGBuffer() ? Shading::Forward : Shading::Deferred;
                        _rayEnabled = false;
                        restart();
                    }
                    if (_maxLightGroup)
                    {
                        ImGui::SameLine();
                        const bool compute = Bistro::lightingGroup(_shading) != 0;
                        if (ImGui::Button(compute ? "Benchmark deferred" : "Benchmark compute"))
                        {
                            _shading = compute ? Shading::Deferred : Shading::Compute;
                            restart();
                        }
                        if (compute && _maxLightGroup >= 16)
                        {
                            bool large = _shading == Shading::Compute16;
                            if (ImGui::Checkbox("16x16 lighting groups", &large))
                            {
                                _shading = large ? Shading::Compute16 : Shading::Compute;
                                restart();
                            }
                        }
                    }
                    if (usesGBuffer())
                    {
                        if (_canTrace && ImGui::Checkbox("Ray query sun shadows", &_rayEnabled))
                            restart();
                        if (!_canTrace)
                            ImGui::TextDisabled("Ray queries unavailable");
                        if (_rayEnabled && ImGui::Checkbox("Soft shadows", &_soft))
                            restart();
                        if (softShadows())
                        {
                            if (ImGui::SliderFloat("Sun radius", &_sunRadius, .1f, 2.f, "%.2f deg",
                                                   ImGuiSliderFlags_AlwaysClamp))
                                _shadowFrame = 0;
                            if (ImGui::IsItemDeactivatedAfterEdit())
                                restart();
                            if (ImGui::Checkbox("Checkerboard shadows", &_checkerboard))
                                restart();
                        }
                        ImGui::BeginDisabled(_clas);
                        if (_rayEnabled && _canOmm && ImGui::Checkbox("Opacity micromaps", &_omm))
                            rebuild = true;
                        if (_rayEnabled && ImGui::Checkbox("BLAS compaction", &_compactBlas))
                            rebuild = true;
                        ImGui::EndDisabled();
                        if (_rayEnabled && _canClas && ImGui::Checkbox("Cluster acceleration (CLAS)", &_clas))
                            rebuild = true;
                        if (_rayEnabled && _clas && ImGui::Checkbox("Compact clusters", &_packClas))
                            rebuild = true;
                        if (_rayEnabled && !_canClas)
                            ImGui::TextDisabled("CLAS unavailable");
                        if (_rayEnabled && _clas && (_omm || _compactBlas))
                            ImGui::TextDisabled("OMM and triangle BLAS compaction paused");
                        if (rebuild)
                        {
                            // These options change the initial BLAS build. The panel is shown
                            // after measurement, before recording this frame or resetting its fence.
                            EX_TRY(waitForFrames());
                            discardRayScene();
                            restart();
                        }
                        if (_rayEnabled && !_canOmm)
                            ImGui::TextDisabled("Opacity micromaps unavailable");
                        static constexpr const char* views[] = {
                            "Lit", "Albedo", "Shading normal", "Geometric normal", "Roughness / metal",
                            "Emission", "Foliage / glass", "Sun visibility", "Parallax visibility",
                            "Raw shadow rays", "Reconstructed mask"};
                        const int count = IM_ARRAYSIZE(views) - !softShadows() - !checkerboardShadows();
                        if (ImGui::Combo("G-Buffer", &_inspect, views, count))
                            _meshletView = 0;
                    }
                    if (!_indirectFrames.empty())
                    {
                        benchmarkButton(Submission::Direct, "Benchmark direct");
                        benchmarkButton(Submission::Mdi, "Benchmark fixed MDI");
                        if (_canCompact)
                            benchmarkButton(Submission::Compact, "Benchmark compact MDI");
                        if (textureTable.size)
                            benchmarkButton(Submission::Bindless, "Benchmark bindless");
                        if (_canHiZ)
                        {
                            benchmarkButton(Submission::HiZ, "Benchmark bindless + Hi-Z");
                            benchmarkButton(Submission::Temporal, "Benchmark temporal Hi-Z");
                            if (_meshlets)
                                benchmarkButton(Submission::Meshlets, "Benchmark meshlets");
                            if (_drawMesh)
                                benchmarkButton(Submission::MeshShader, "Benchmark mesh shaders");
                            if (_canTask)
                                benchmarkButton(Submission::TaskShader, "Benchmark task shaders");
                        }
                    }
                    if (_submission == Submission::TaskShader)
                    {
                        ImGui::Text("Cones %s | %.1f rejected | %.0f tris", coneMode(), _run.coneRejected,
                                    _run.coneTriangles);
                        ImGui::Text("Cone %s / %s | %u B/cone | %.1f KiB saved", coneBoundsName(),
                                    coneFormatName(), coneBytes(), double(coneSavings()) / 1024.);
                        ImGui::BeginDisabled(!_canSwitchPayload);
                        if (ImGui::Checkbox("Packed task payload", &_packedPayload))
                        {
                            selectTaskShader();
                            restart();
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::Text("%u B/group", taskPayloadBytes());
                        if (ImGui::Checkbox("Cone culling", &_testCones))
                        {
                            selectTaskShader();
                            restart();
                        }
                        if (!_testCones)
                            ImGui::TextDisabled("Direct task payload");
                        else if (ImGui::Checkbox("Atomic task compaction", &_atomicTask))
                        {
                            selectTaskShader();
                            restart();
                        }
                        if (ImGui::Checkbox("Force single-sided (experiment)", &_forceSingle))
                            restart();
                    }
                    if (usesMeshShader())
                    {
                        int view = _meshletView;
                        if (ImGui::Combo("M   Meshlet view", &view, meshletViews, IM_ARRAYSIZE(meshletViews)))
                            setMeshletView(view);
                        if (_meshletView == 1)
                            ImGui::TextDisabled("Color by meshlet header offset");
                        if (_meshletView == 2)
                            ImGui::TextDisabled("LOD 0 green | 1 orange | 2 purple");
                        if (_meshletView == 3)
                            ImGui::TextDisabled("Blue 0%% | Green 50%% | Red %u triangles", _maxTriangles);
                        if (_meshletView)
                            ImGui::TextDisabled("Turn off before timing the lit scene");

                        ImGui::BeginDisabled(!canFetchNative());
                        if (ImGui::Checkbox("Native 8/16-bit meshlet fetch", &_nativeFetch))
                        {
                            selectTriangleShaders();
                            restart();
                        }
                        ImGui::EndDisabled();
                        if (!canFetchNative())
                            ImGui::TextDisabled(_packMeshlets ? "8/16-bit storage unavailable"
                                                             : "Requires meshlets or full packing");
                        if (_meshQueries.pool &&
                            ImGui::Checkbox("Mesh primitive queries", &_meshQueries.enabled))
                            restart();
                        if (_meshQueries.enabled && _meshQueries.pool && _run.finished)
                        {
                            const auto& q = _run.meshQueries;
                            ImGui::Text("GPU generated %.0f   |   %u / %u frames",
                                        q.average(q.first + q.late), q.frames, _run.samples);
                            if (_run.temporal)
                                ImGui::Text("Early %.0f   |   Late %.0f", q.average(q.first),
                                            q.average(q.late));
                            if (q.differences)
                                ImGui::Text("Differs from visibility in %u frames", q.differences);
                        }
                        if (ImGui::Combo("Triangle culling", &_triangleMode, triangleModes,
                                         _canCountTriangles ? 3 : 2))
                        {
                            selectTriangleShaders();
                            restart();
                        }
                        if (_triangleMode == 2 && _run.finished)
                        {
                            const auto& [kept, outside, small, back] = _run.primitives;
                            ImGui::Text("Kept %.0f | Outside %.0f", kept, outside);
                            ImGui::Text("Subpixel %.0f | Back-facing %.0f", small, back);
                            if (_run.primitiveMismatches)
                                ImGui::Text("Counter mismatch in %u frames", _run.primitiveMismatches);
                            ImGui::TextDisabled("Counters affect GPU time");
                        }
                    }
                    ImGui::BeginDisabled(!_stats.queue.frustumCulling || !_occlusionEnabled);
                    if (_canSpd && supportsOcclusion() &&
                        ImGui::Button(useSpd() ? "Benchmark per-mip Hi-Z" : "Benchmark single-pass Hi-Z"))
                    {
                        _requestSpd = !_requestSpd;
                        restart();
                    }
                    if (supportsOcclusion())
                    {
                        if (ImGui::Combo("Hi-Z mip", &_hizMode, hizModes, IM_ARRAYSIZE(hizModes)))
                            restart();
                        if (ImGui::Combo("Hi-Z bounds", &_hizBounds, hizBoundsNames,
                                         IM_ARRAYSIZE(hizBoundsNames)))
                            restart();
                    }
                    ImGui::EndDisabled();
                    if (ImGui::Button(_autoLod ? "Benchmark LOD 0" : "Benchmark automatic LOD"))
                    {
                        _autoLod = !_autoLod;
                        restart();
                    }
                    if (ImGui::Combo("Frustum bounds", &_frustumBounds, frustumBoundsNames,
                                     IM_ARRAYSIZE(frustumBoundsNames)))
                        restart();
                    if (activeFrustumBounds() != _frustumBounds)
                        ImGui::TextDisabled("Using sphere planes for direct or frozen views");
                    ImGui::BeginDisabled(!_autoLod);
                    if (ImGui::Checkbox("Bounding sphere LOD", &_sphereLod))
                        restart();
                    if (ImGui::SliderFloat("Camera LOD budget", &_lodPixels, minLodPixels, maxLodPixels,
                                           "%.3f px", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp))
                        resetHistory();
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        restart();
                    ImGui::TextDisabled("0-9   1 to 512 px   |   Lower keeps more detail");
                    ImGui::EndDisabled();
                    if (!usesMeshlets() &&
                        ImGui::Button(_byMaterial ? "Benchmark primitives" : "Benchmark material groups"))
                    {
                        _byMaterial = !_byMaterial;
                        restart();
                    }
                    if (ImGui::Checkbox("Physically based lighting (B)", &_pbr))
                        changeLighting();
                    ImGui::Text("Material AF %.2fx (requested %ux)   LOD bias %+.3f",
                                materialAnisotropy, _requestedAF, mipBias());
                    if (ImGui::Combo("Mip LOD bias (F7)", &_biasMode, biasModes, IM_ARRAYSIZE(biasModes)))
                        restart();
                    if (_pbr && _heightCount && ImGui::Combo("Parallax occlusion (9)", &_pom, pomModes,
                                                            IM_ARRAYSIZE(pomModes)))
                        restart();
                    if (_pbr && _heightCount && _pom && ImGui::Checkbox("Parallax self-shadowing (8)", &_pomShadows))
                        restart();
                    if (_pbr && ImGui::Combo("Specular AA (Page Down)", &_specularAA, specularModes,
                                             IM_ARRAYSIZE(specularModes)))
                        changeLighting();
                    if (_pbr && _maxLightGroup)
                    {
                        if (ImGui::Checkbox("Image-based lighting (I)", &_ibl))
                            changeIBL();
                        if (_ibl)
                        {
                            if (ImGui::Combo("Reflection probes (R)", &_probeMode, probeModes,
                                             int(std::size(probeModes))))
                                changeIBL();
                            if (_canDepthPyramid && ImGui::Checkbox("Screen space reflections (T)", &_ssr))
                            {
                                _ssrMask = false;
                                restart();
                            }
                            if (useSSR())
                            {
                                if (ImGui::Checkbox("Stochastic SSR (GGX, 1 ray)", &_stochasticSSR))
                                    restart();
                                if (ImGui::Checkbox("Temporal SSR + denoising (N)", &_temporalSSR))
                                    restart();
                                if (_temporalSSR)
                                {
                                    if (_ssrWeights[0])
                                        ImGui::Checkbox("Neural spatial SSR", &_neuralSSR);
                                    else if (_stochasticSSR)
                                        ImGui::TextDisabled("Enable neural SSR at startup with EUGENIX_BISTRO_SSR_DENOISER=neural");
                                    ImGui::Text("SSR filter: %s", ssrFilterName());
                                }
                                if (ImGui::Checkbox("SSR confidence (V)", &_ssrMask))
                                    _contactView = _aoView = false;
                                if (ImGui::SliderFloat("SSR distance", &_ssrDistance, 2.f, 60.f, "%.1f",
                                                       ImGuiSliderFlags_AlwaysClamp))
                                    _ssrFrame = 0;
                            }
                            if (ImGui::SliderFloat("IBL intensity", &_iblIntensity, .1f, 3.f, "%.2f",
                                                   ImGuiSliderFlags_AlwaysClamp))
                                _giFrame = _ssrFrame = 0;
                        }
                    }
                    if (_pbr && _gi.controls(_giFrame))
                    {
                        if (_gi.enabled && _gi.view)
                        {
                            selectVolumeView(0);
                            _dof.visualize = false;
                        }
                        restart();
                    }
                    if (ImGui::Checkbox("Temporal AA (Y)", &_taa))
                        changeAA();
                    if (useTAA())
                    {
                        if (ImGui::Checkbox("Dynamic resolution (End)", &_drs.enabled))
                            targetsDirty = true;
                        if (_drs.enabled)
                        {
                            ImGui::SliderInt("Target FPS", &_drs.fps, Resolution::minFps, Resolution::maxFps,
                                             "%d", ImGuiSliderFlags_AlwaysClamp);
                            if (ImGui::IsItemDeactivatedAfterEdit())
                                restart();
                            ImGui::Text("Scale %u%%   GPU budget %.2f ms", renderScale(), _drs.budget());
                            if (_drs.filteredMs)
                                ImGui::Text("Filtered GPU %.2f ms", _drs.filteredMs);
                            else
                                ImGui::TextDisabled("Waiting for GPU timestamps");
                            const auto& n = _drs.frames;
                            ImGui::Text("Tour 100/85/75/67%%   %u / %u / %u / %u", n[0], n[1], n[2], n[3]);
                            ImGui::Text("Changes %u   Over budget %u / %u", _drs.changes, _drs.overBudget, _drs.timed);
                        }
                        else if (ImGui::Combo("TSR (Home)", &_tsr, "Native\0" "85%\0" "75%\0" "67%\0"))
                            targetsDirty = true;
                        ImGui::Text("Render %u x %u  ->  %u x %u", _renderExtent.width, _renderExtent.height,
                                    extent.width, extent.height);
                        if (ImGui::Checkbox("Temporal stability (Page Up)", &_stability))
                            restart();
                        ImGui::SliderFloat("TAA sharpening", &_taaSharpen, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::Checkbox("Motion vectors (U)", &_motionView);
                        if (_motionView)
                            ImGui::TextDisabled("Black: still   Magenta: no history   Full at 12 px/frame");
                    }
                    else if (_taa)
                        ImGui::TextDisabled("FXAA in diagnostic views");
                    if (useMotionVectors() && ImGui::Checkbox("Moving sphere test", &_motionTest))
                        restart();
                    if (_pbr && _exposureHistory && ImGui::Checkbox("Auto exposure (Backspace)", &_autoExposure))
                        restart();
                    if (useAutoExposure())
                    {
                        if (_meterReading)
                            ImGui::Text("Exposure %.2fx   EV %+.2f   Target %+.2f", _meterReading->x,
                                        _meterReading->y, _meterReading->z);
                        if (night())
                            ImGui::TextDisabled("Night bias -1.45 EV   Total %+.2f EV", exposureCompensation());
                        ImGui::SliderFloat("Compensation (EV)", &_compensation, -2.f, 2.f, "%+.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Adapt to dark (1/s)", &_darkRate, .2f, 8.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Adapt to light (1/s)", &_brightRate, .2f, 8.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                    }
                    else if (!_pbr || !_autoExposure || !_exposureHistory)
                        ImGui::SliderFloat("Exposure", &_exposure, .2f, 2.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    if (useCameraEffects() && _dof.controls(_focus))
                        restart();
                    if (useCameraEffects() && !(_dof.enabled && _dof.visualize) && _blur.controls())
                        restart();
                    if (useCameraEffects() && _gradeLut && _grade.controls())
                        restart();
                    int bloom = int(_bloomMode);
                    if (useCameraEffects() &&
                        ImGui::Combo("Bloom mode (Enter)", &bloom, bloomModes, IM_ARRAYSIZE(bloomModes)))
                    {
                        _bloomMode = Bloom(bloom);
                        restart();
                    }
                    ImGui::SliderFloat("Bloom", &_glow, 0.f, .25f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    if (activeBloom() != Bloom::Classic)
                    {
                        ImGui::SliderFloat("Threshold", &_bloomThreshold, .2f, 3.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Soft knee", &_bloomKnee, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Bloom radius", &_bloomRadius, .4f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (activeBloom() == Bloom::Lens)
                    {
                        ImGui::SliderFloat("Lens streaks", &_streaks, 0.f, .15f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Ghosts and halo", &_ghosts, 0.f, .08f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (_pbr && ImGui::Combo("Ambient occlusion (G)", &_aoMode, aoModes, IM_ARRAYSIZE(aoModes)))
                        restart();
                    if (ImGui::Checkbox("AO visibility (J)", &_aoView))
                        _contactView = _ssrMask = false;
                    if (_pbr && _allowLampMaps && !_meshletView)
                    {
                        if (ImGui::Checkbox("Local light shadows (\\)", &_local.enabled))
                        {
                            _local.view = false;
                            changeLighting();
                        }
                        if (_local.enabled && ImGui::Checkbox("Show lamp visibility (')", &_local.view))
                        {
                            changeShadowView(_local.view, _csm.view);
                        }
                    }
                    if (_pbr && !_rayEnabled && !_meshletView)
                    {
                        if (_shadow->extent.width > shadowSize)
                        {
                            if (ImGui::Checkbox("Cascaded shadows ([)", &_csm.enabled))
                            {
                                _csm.view = false;
                                restart();
                            }
                            if (useCSM() && useWind() && ImGui::Checkbox("Static shadow cache (Del)", &_csm.cache))
                                restart();
                            if (useCSM() && ImGui::Checkbox("Show cascades (])", &_csm.view))
                            {
                                changeShadowView(_csm.view, _local.view);
                            }
                        }
                        else
                            ImGui::TextDisabled("CSM atlas not allocated at startup");
                        if (ImGui::Checkbox("PCSS (=)", &_pcss))
                            restart();
                        if (_pcss)
                        {
                            if (ImGui::SliderFloat("PCSS sun radius", &_pcssRadius, .1f, 2.f, "%.2f deg",
                                                   ImGuiSliderFlags_AlwaysClamp))
                                resetHistory();
                            if (ImGui::IsItemDeactivatedAfterEdit())
                                restart();
                        }
                        if (ImGui::Checkbox("Contact shadows (X)", &_contacts))
                        {
                            _contactView = false;
                            restart();
                        }
                        if (_contacts)
                        {
                            if (ImGui::Checkbox("Contact visibility (Z)", &_contactView))
                                _aoView = _ssrMask = false;
                            bool changed = ImGui::SliderFloat("Contact length", &_contactLength, .05f, 1.f, "%.2f",
                                                              ImGuiSliderFlags_AlwaysClamp);
                            changed |= ImGui::SliderFloat("Contact strength", &_contactStrength, 0.f, 1.f, "%.2f",
                                                          ImGuiSliderFlags_AlwaysClamp);
                            if (changed)
                                resetHistory();
                        }
                    }
                    if (useGTAO() && ImGui::SliderFloat("GTAO radius", &_aoRadius, .2f, 3.f, "%.2f",
                                                       ImGuiSliderFlags_AlwaysClamp))
                        _aoFrame = 0;
                    if (_pbr && ImGui::Combo("Weather (F12)", &_weather.mode, Bistro::Weather::modes,
                                             IM_ARRAYSIZE(Bistro::Weather::modes)))
                        changeLighting();
                    if (_pbr && ImGui::Checkbox("Foliage wind (Insert)", &_weather.wind))
                        restart();
                    if (useWind())
                    {
                        ImGui::SliderFloat("Wind strength", &_weather.windStrength, .1f, 1.5f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::TextDisabled(!useCSM() ? "Static shadow maps" :
                                            useShadowCache() ? "Cached scene + moving foliage" : "Full cascade redraw");
                    }
                    if (drawRain() && ImGui::Checkbox("Lens droplets (`)", &_droplets))
                        restart();
                    if (drawDroplets())
                    {
                        ImGui::SliderFloat("Drop density", &_dropDensity, .1f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Refraction", &_dropRefraction, .1f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (usePhysicalSky() && ImGui::Combo("Clouds (/)", &_weather.clouds, Bistro::Weather::cloudModes,
                                                        IM_ARRAYSIZE(Bistro::Weather::cloudModes)))
                        changeLighting();
                    if (_pbr && ImGui::Checkbox("Physical sky (Space)", &_physicalSky))
                        changeLighting();
                    if (usePhysicalSky() && ImGui::Combo("Sky (Shift+Space, F11)", &_skyMode, skyModes,
                                                        IM_ARRAYSIZE(skyModes)))
                        changeLighting();
                    if (_pbr && ImGui::Checkbox("Volumetric lighting (F)", &_volumetrics))
                    {
                        _volumeView = 0;
                        restart();
                    }
                    bool fogChanged = ImGui::SliderFloat("Haze", &_haze, 0.f, 2.f, "%.2f",
                                                         ImGuiSliderFlags_AlwaysClamp);
                    if (useVolumetrics())
                    {
                        if (ImGui::Checkbox("God rays (;)", &_godRays))
                            restart();
                        if (_godRays)
                            fogChanged |= ImGui::SliderFloat("Shaft strength", &_shaftStrength, .1f, 2.f, "%.2f",
                                                            ImGuiSliderFlags_AlwaysClamp);
                        int view = volumeView();
                        if (ImGui::Combo("Volume view (Shift+F)", &view, "Scene\0In-scattering\0Transmittance\0"))
                            selectVolumeView(view);
                        fogChanged |= ImGui::SliderFloat("Height falloff", &_fogFalloff, 0.f, .5f, "%.2f",
                                                        ImGuiSliderFlags_AlwaysClamp);
                        fogChanged |= ImGui::SliderFloat("Anisotropy", &_anisotropy, 0.f, .85f, "%.2f",
                                                        ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (fogChanged)
                        _taaFrame = 0;
                }
                else
                    ImGui::Text("Benchmark   %u / %u", std::min(_run.submitted, _run.samples + _run.warmup),
                                _run.samples + _run.warmup);
                ImGui::TextDisabled("F10   Culling %s   |   Frustum %s",
                                    _stats.queue.frustumCulling ? "on" : "off",
                                    _stats.queue.frustumCulling && _frustumEnabled ? frustumBoundsName() : "off");
                if (heaps)
                {
                    ImGui::Text("Descriptor heaps   %.2f MiB   peak %u / %u rows",
                                Bistro::VideoMemory::mib(heaps->bytes()), heaps->peakRows(), maxDraws);
                    const auto binds = std::max(1u, _heapStats.binds);
                    ImGui::Text("Cache %s (%s)   resources %.1f%%   UBO %.1f%%",
                                heaps->persistent() ? "on" : "off", heaps->memoryName(),
                                100. * _heapStats.resourceHits / binds, 100. * _heapStats.uniformHits / binds);
                    ImGui::Text("Measured   %u write calls   %u descriptors", _heapStats.calls,
                                _heapStats.writes);
                }
                else
                    ImGui::TextUnformatted("Descriptor sets");
                ImGui::Text("Geometry   %s   %.1f ms", _geometryCache.status, _geometryCache.elapsedMs);
                if (_geometryCache.bytes)
                    ImGui::Text("Geometry cache   %.2f MiB", Bistro::VideoMemory::mib(_geometryCache.bytes));
                ImGui::Text("Meshoptimizer   %s   |   LOD   %s", _optimization, _autoLod ? "auto" : "off");
                ImGui::Text("LOD generation   %s   |   %s %.3f px", lodGenerationName(),
                            lodBoundsName(), cameraPixelBudget());
                ImGui::Text("LOD weights %s   normal %.1f   UV %.1f", _lodProfile.name,
                            _lodProfile.weights.normal, _lodProfile.weights.uv);
                ImGui::Text("LOD error %s   LOD1 / LOD2   %u / %u primitives", lodErrorName(),
                            _lodPrimitives[0], _lodPrimitives[1]);
                ImGui::Text("Index filter %s   %u -> %u triangles", _indexFilter.c_str(),
                            _totalTriangles + _filtering.removed(), _totalTriangles);
                if (_filtering.removed())
                    ImGui::Text("Removed %u degenerate / %u duplicate   %u primitives changed",
                                _filtering.degenerate, _filtering.duplicates, _filtering.affected);
                if (_remapping.input)
                {
                    ImGui::Text("Vertex remap %s   %u -> %u vertices", _vertexRemap.c_str(),
                                _remapping.input, _remapping.output());
                    ImGui::Text("Removed %u duplicate / %u unused   %u primitives changed",
                                _remapping.duplicates, _remapping.unused, _remapping.affected);
                }
                ImGui::Text("Submission   %s", Bistro::submissionName(_submission));
                if (const auto group = Bistro::lightingGroup(_shading))
                {
                    const auto grid = Bistro::lightingGrid(_renderExtent, _shading);
                    ImGui::Text("Compute lighting %ux%u | %ux%u groups", group, group, grid.width, grid.height);
                }
                else
                    ImGui::Text("Shading   %s%s", usesGBuffer() ? "Deferred" : "Forward",
                                needsSurfaceData() ? " / 12 B per pixel for G-Buffer" : "");
                ImGui::Text("Sun shadows   %s", shadowMode());
                if (useCSM())
                    ImGui::Text("CSM   %.0f / %.0f m   |   updates %u / %u", Bistro::CascadedShadows::ends[0],
                                Bistro::CascadedShadows::ends[1], _csm.updates[0], _csm.updates[1]);
                if (_staticCascades)
                    ImGui::Text("Shadow cache   %s   %.2f MiB   |   static updates %u / %u",
                                useShadowCache() ? "on" : "idle", Bistro::VideoMemory::mib(_staticCascades->allocationBytes()),
                                _csm.staticUpdates[0], _csm.staticUpdates[1]);
                if (_rayEnabled && _rays)
                {
                    ImGui::Text("RT LOD %s   %u triangles   %.2f%% saved", _rayLod.policy.adaptive ? "auto" : "off",
                                _rayLod.triangles, _rayLod.saved(_totalTriangles));
                    if (_rayLod.policy.adaptive)
                        ImGui::Text("Error %.5g   LOD 0 / 1 / 2   %u / %u / %u", _rayLod.policy.budget,
                                    _rayLod.levels[0], _rayLod.levels[1], _rayLod.levels[2]);
                }
                if (_rayEnabled && _rays && _rays->opacity)
                {
                    const auto& map = *_rays->opacity;
                    ImGui::Text("OMM L2   %u opaque / %u clear / %u unknown",
                                map.opaque, map.transparent, map.unknown);
                    ImGui::Text("OMM   %.2f MiB retained / %.2f MiB temporary",
                                Bistro::VideoMemory::mib(map.residentBytes()),
                                Bistro::VideoMemory::mib(map.temporaryBytes));
                    if (map.bakeMs)
                        ImGui::Text("OMM bake   %.3f ms GPU (once)", *map.bakeMs);
                }
                if (_targets->filteredMask)
                    ImGui::Text("Shadow filter   %.2f MiB", Bistro::VideoMemory::mib(filterBytes()));
                if (_rays)
                {
                    if (_rays->clusterCount)
                        ImGui::Text("CLAS %u   %.2f / %.2f MiB payload / reserved", _rays->clusterCount,
                                    Bistro::VideoMemory::mib(_rays->clusterPayload),
                                    Bistro::VideoMemory::mib(_rays->clusterBytes));
                    if (_rays->alpha != Bistro::ShadowAlpha::Alpha)
                        ImGui::Text("Opaque   %u / %zu groups   |   %.1f%% RT triangles",
                                    _rays->opaqueGroups, _groups.size(),
                                    100. * _rays->opaqueTriangles / _rayLod.triangles);
                    ImGui::Text("Acceleration structures %.2f MiB", Bistro::VideoMemory::mib(_rays->bytes));
                    ImGui::Text("AS + OMM %.2f MiB   |   Scratch %.2f MiB",
                                Bistro::VideoMemory::mib(_rays->residentBytes()),
                                Bistro::VideoMemory::mib(_rays->scratchBytes));
                    if (auto setup = _rays->setupMs())
                        ImGui::Text("AS setup total   %.3f ms GPU (once)", *setup);
                    if (_rays->buildMs)
                        ImGui::Text("AS build   %.3f ms GPU (once)", *_rays->buildMs);
                    if (_rays->savedBytes)
                    {
                        ImGui::Text("%s saved %.2f MiB", _rays->clusterCount ? "CLAS" : "BLAS",
                                    Bistro::VideoMemory::mib(_rays->savedBytes));
                        if (_rays->compactMs)
                            ImGui::Text("%s   %.3f ms GPU (once)",
                                        _rays->clusterCount ? "CLAS move + CBLAS + TLAS" : "BLAS copy + TLAS",
                                        *_rays->compactMs);
                    }
                    else if (_compactBlas && !_clas)
                        ImGui::TextDisabled("BLAS kept at original size");
                }
                ImGui::Text("Packing %s | %u B/vertex | %.2f MiB saved", _packing.c_str(),
                            _city.layout.strides[0],
                            Bistro::VideoMemory::mib(_vertexSavings + _meshletSavings));
                ImGui::Text("BC7 %u sRGB / %u linear | BC5 %u | RGBA %u", _bc7Srgb, _bc7Linear, _bc5, _rgba);
                if (_fallbackCount)
                    ImGui::TextDisabled("RGBA fallback for %u maps", _fallbackCount);
                ImGui::Text("Meshlet build %s | LOD0 %.2f tris/cluster",
                            Bistro::meshletBuildName(_meshletBuild), _lod0.trianglesPerMeshlet);
                if (_meshletBuild == Bistro::MeshletBuild::Hybrid)
                {
                    ImGui::Text("Hybrid   %u spatial / %u raster", _hybrid.spatial, _hybrid.raster);
                    ImGui::Text("Spatial LOD 0 / 1 / 2   %u / %u / %u", _hybrid.levels[0],
                                _hybrid.levels[1], _hybrid.levels[2]);
                }
                if (_meshData)
                    ImGui::Text("Mesh group   %u lanes", _meshGroupSize);
                if (_canTask)
                    ImGui::Text("Task group   %u lanes", _taskGroupSize);
                ImGui::Text("Meshlet limit %u / %u   LOD0 peak %u | %u at limit",
                            Bistro::MeshletData::maxVertices, _maxTriangles, _lod0.peakTriangles, _lod0.atLimit);
                ImGui::Text("LOD0 total AABB area   %.2f", _lod0.area);
                if (_lod0.vertexRefs)
                    ImGui::Text("LOD0 vertex refs   %llu | %.3f / triangle",
                                static_cast<unsigned long long>(_lod0.vertexRefs),
                                double(_lod0.vertexRefs) / _totalTriangles);
                if (_meshData)
                    ImGui::Text("Mesh shader payload order   %s", meshletOrderName());
                if (_packMeshlets && !_meshData)
                    ImGui::TextDisabled("Meshlet storage unavailable");
                if (supportsOcclusion())
                    ImGui::Text("Pyramid   %s", !_stats.queue.frustumCulling || !_occlusionEnabled ? "Off"
                                                : useSpd() ? "Single pass (SPD)" : "Per mip");
                if (usesBindless())
                    ImGui::Text("Texture table   %u maps / %zu materials", textureTable.size, _groups.size());
                if (ImGui::TreeNode("Mesh traffic model"))
                {
                    const auto& [before, after] = _traffic;
                    if (_meshletBuild != Bistro::MeshletBuild::Scan)
                        ImGui::TextDisabled("Before meshlet building");
                    ImGui::Text("ACMR (16)   %.3f -> %.3f", before.acmr(), after.acmr());
                    ImGui::Text("Fetch (32 B source)   %.2f -> %.2f MiB",
                                Bistro::VideoMemory::mib(before.fetchedBytes),
                                Bistro::VideoMemory::mib(after.fetchedBytes));
                    ImGui::TreePop();
                }
                if (ImGui::Button("F5   Reload shaders"))
                    _reload.request();
                ImGui::SameLine();
                ImGui::Checkbox("F6   Watch GLSL", &_reload.watch);
                _profiler.draw(_run);
                ImGui::Separator();
                if (ImGui::Button(_viewpoint.active ? "F2   Benchmark this view" : "F2   Run benchmark"))
                    restart();
                ImGui::SameLine();
                ImGui::TextDisabled("F1   Panel    F3   Stats");
            }
            ImGui::End();
            return {};
        }

        Params camera(float cursor)
        {
            const auto& shot = shots[size_t(cursor)];
            const auto* pose = _run.finished ? (_viewpoint.active ? &_viewpoint.camera : nullptr)
                                             : (_fixedCamera ? &*_fixedCamera : nullptr);
            auto eye = pose ? pose->Position() : mix(shot.from, shot.to, fract(cursor));
            if (!_dof.follow)
                _focus = _dof.distance;
            else if (!pose)
                _focus = length(shot.focus - eye);

            // Resolve the camera before jitter, frustum culling, cascades and motion vectors.
            // A recorded path owns its cuts independently of the benchmark's four tour shots.
            bool cut = _lastShot != size_t(cursor);
            _lastShot = size_t(cursor);
            Eugenix::Scene::Camera tracked;
            if (_cameraRecorder.active())
            {
                if (pose)
                    tracked = *pose;
                else if (!_cameraRecorder.playing())
                    tracked = Bistro::Viewpoint::lookAt(eye, shot.focus);

                cut = _cameraRecorder.apply(tracked, cut, &_focus);
                pose = &tracked;
                eye = tracked.Position();
            }
            if (cut || _playingTrack != _cameraRecorder.playing())
                resetHistory();
            _playingTrack = _cameraRecorder.playing();
            if (!_run.finished && _playingTrack)
                _measuredTrack = true;
            // Preserve the original daytime direction. The low sun looks down the third street.
            vec3 sun = normalize(vec3(0.f, 1.25f, 1.f));
            if (night())
                sun = normalize(vec3(-.34f, .64f, .73f));
            else if (usePhysicalSky() && _skyMode == 1)
                sun = normalize(vec3(.62f, .09f, .78f));
            const vec3 center(0, 4, 0);
            Params p{};
            mat4 toVulkan(1.f);
            toVulkan[2][2] = toVulkan[3][2] = .5f;
            const auto view = pose ? pose->View() : lookAtRH(eye, shot.focus, vec3(0, 1, 0));
            const float aspect = float(width()) / height();
            p.vp = perspectiveNO(radians(verticalFov), aspect, cameraNear, cameraFar) * view;
            // The unjittered frustum contains all pixel centres even after a subpixel shift.
            // Hi-Z already expands projected bounds by one pixel. Keep its projection symmetric.
            _stableVP = p.vp;
            if (useTAA() && _taaFrame)
            {
                const auto shift = Bistro::taaJitter(_taaFrame, useTSR());
                _jitterUV = vec2(shift[0] / _renderExtent.width, shift[1] / _renderExtent.height);
                for (int i = 0; i < 4; ++i)
                {
                    p.vp[i].x += 2.f * _jitterUV.x * p.vp[i].w;
                    p.vp[i].y += 2.f * _jitterUV.y * p.vp[i].w;
                }
            }
            else
                _jitterUV = vec2(0);
            p.inverseVP = inverse(toVulkan * p.vp);
            constexpr float halfWidth = .5f * shadowWidth;
            p.lightVP = toVulkan * orthoNO(-halfWidth, halfWidth, -halfWidth, halfWidth, shadowNear, shadowFar) *
                        lookAtRH(center + sun * 115.f, center, vec3(0, 1, 0));
            // Orthographic depth and UV have different scales. Convert both to metres first.
            constexpr float texel = shadowWidth / shadowSize;
            constexpr float range = shadowFar - shadowNear;
            const float scale = usePCSS() ? std::tan(radians(_pcssRadius)) * range / texel : 0.f;
            p.shadowFilter = vec4(scale, maxPenumbra, halfWidth * texel / range,
                                  float(shadowSize) / _shadow->extent.width);
            if (useCSM())
            {
                const vec3 forward(-view[0].z, -view[1].z, -view[2].z);
                p.cascades = Bistro::CascadedShadows::fit(p.lightVP, eye, forward,
                                                          std::tan(.5f * radians(verticalFov)), aspect);
            }
            p.eye = eye;
            p.specularAA = _pbr ? float(_specularAA) : 0.f;
            // Zero for legacy, negative for analytic PBR, positive for IBL intensity.
            p.positionStep = vec4(_positionStep, useIBL() ? _iblIntensity : (_pbr ? -1.f : 0.f));
            p.sun = vec4(sun, 0);
            p.settings = {_exposure, _glow, _haze * (useWeather() && _weather.mode == 1 ? 1.45f : 1.f), 0};
            p.probeFrame = vec4(normalize(vec2(.91f, .414f)), float(activeProbeMode()),
                                night() ? 2.f : float(usePhysicalSky()));
            p.probes = localProbes;
            p.rainVP = Bistro::Weather::projection();
            p.wind = useWind() ? _weather.windParameters() : vec4(0);
            p.weather = useWeather() ? _weather.parameters() : vec4(0);
            p.clouds = useClouds() ? _weather.cloudParameters() : vec4(0);
            p.shafts = vec4(useGodRays() ? _shaftStrength : 0.f, 0, 0, 0);
            p.lamps = LocalShadows::lamps;
            p.localShadow = vec4(float(useLocalShadows()), LocalShadows::nearPlane,
                                 float(LocalShadows::tileSize), LocalShadows::scale);
            return p;
        }

        Result<> bindMaterial(Pass<Params>& pass, uint32_t material)
        {
            const auto& m = _materials[material];
            pass.params.material = Bistro::materialFlags(m);
            // Binding 10 belongs to the lighting pass and survives material switches.
            bindings.materialMask = 0xf; // Only the four material maps, never depth or lighting LUTs.
            bindings.textures[0] = m.albedo;
            bindings.textures[1] = m.normal;
            bindings.textures[2] = m.properties ? m.properties : m.normal;
            bindings.textures[3] = m.depthMap ? m.depthMap : m.emission ? m.emission : m.albedo;
            bindings.textures[4] = _shadow;
            return bindDraw();
        }

        struct alignas(16) Bake
        {
            float roughness;
            uint32_t samples;
        };

        Result<> bakeIBL()
        {
            // The BRDF integral depends only on the shader, not on the captured environment.
            if (!_lutReady)
            {
                _brdfLut->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
                const auto size = _brdfLut->extent.width;
                EX_TRY(dispatch("BistroBRDF.comp", {.output = _brdfLut, .sync = ComputeSync::ImageTransition},
                                {}, size / 8, size / 8));
                sample(_brdfLut);
                _lutReady = true;
                ++_lutBuilds;
            }

            _irradiance->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings = {.cube = _probe, .output = _irradiance, .sync = ComputeSync::ImageTransition};
            const auto groups = _irradiance->extent.width / 8;
            EX_TRY(run(Kernel<Bake>{"BistroIBL.comp", {-1.f, 1024}}, groups, groups, 6));
            sample(_irradiance);

            EX_TRY(filterSpecular(_prefilter));
            _iblReady = true;
            ++_iblBuilds;
            return {};
        }

        Result<> filterSpecular(Texture* target)
        {
            target->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings = {.cube = _probe, .output = target, .sync = ComputeSync::ImageTransition};
            for (uint32_t mip = 0; mip < target->levels; ++mip)
            {
                bindings.outputLevel = mip;
                const auto count = ((target->extent.width >> mip) + 7) / 8;
                const float roughness = float(mip) / float(target->levels - 1);
                const uint32_t samples = mip <= 2 ? 128u : 512u;
                EX_TRY(run(Kernel<Bake>{"BistroIBL.comp", {roughness, samples}}, count, count, 6));
            }
            sample(target);
            bindings = {};
            return {};
        }

        void bindEnvironment()
        {
            // Inactive branches still need valid cube views before the first local bake.
            // Slot 11 holds a 2D depth view here. Without IBL the street cube
            // already occupies table[0], in place of diffuse irradiance.
            bindings.cube = (useLocalShadows() || useWeather()) ? _lampAtlas : _shadow;
            bindings.textures[5] = useIBL() ? _brdfLut : _shadow;
            bindings.table = {useIBL() ? _irradiance : _probe, useIBL() ? _prefilter : _probe,
                              _localReady ? _localMaps[0] : _probe, _localReady ? _localMaps[1] : _probe};
        }

        Result<> bakeSky(Params p)
        {
            if (useClouds() && !_noiseReady)
            {
                if (!_cloudNoise)
                {
                    EX_ASSIGN(_cloudNoise, texture({256, 256}, VK_FORMAT_R8G8B8A8_UNORM));
                    _cloudNoise->repeat = true;
                    _profiler.memory.targets += _cloudNoise->allocationBytes();
                }
                EX_TRY(screenPass(_noiseBake, p, _cloudNoise, {}));
                _noiseReady = true;
                ++_noiseBuilds;
            }
            // The street-level atmosphere depends on solar elevation, not the camera or tour.
            if (!usePhysicalSky() || _skySunY == p.sun.y)
                return {};
            p.settings.x = float(_skyView->extent.width);
            p.settings.y = float(_skyView->extent.height);
            EX_TRY(screenPass(_skyBake, p, _skyView, {}));
            _skySunY = p.sun.y;
            ++_skyBuilds;
            return {};
        }

        Result<> drawSky(Params p, bool probe)
        {
            // Far-plane depth equality fills only uncovered pixels without changing depth or motion.
            if (probe)
                p.inverseVP = inverse(p.vp);
            p.settings.w = float(probe);
            bindings = {.textures = {_skyView, useClouds() ? _cloudNoise : _skyView}};
            select(_quad);
            use(_sky);
            _sky.params = p;
            return vertices(3);
        }

        Result<> captureProbe(Params p, vec3 origin)
        {
            // The capture shader never samples a probe. Drop the previous dispatch's bindings too.
            bindings = {};
            p.eye = origin;
            p.shafts.w = 0.f; // Probe captures retain native, view-independent materials.
            p.shafts.y = 0.f;
            p.shafts.z = materialAnisotropy;
            // The probe is static. Capture the settled film without animated ripples.
            if (useWeather())
                p.weather.x = 1.f;
            const auto faces = Math::Cubemap::ViewProjectionsNO(vec3(p.eye), .1f, 210.f);
            clearColor(0, 0, 0, 0);
            for (size_t i = 0; i < faces.size(); ++i)
            {
                const auto face = _subresources ? _probePlan.steps[i].pass.output.range.layer : uint32_t(i);
                begin({_probe}, _probeDepth, false, nullptr, int(face), false, {}, _subresources);
                p.vp = faces[face];
                select(_city);
                bindings = {.cube = (useLocalShadows() || useWeather()) ? _lampAtlas : _shadow};
                use(_capture);
                _capture.params = p;
                for (const auto& part : _groups)
                {
                    EX_TRY(bindMaterial(_capture, part.material));
                    drawIndexedBound(part.count, 1, part.first, 0);
                }
                if (usePhysicalSky())
                    EX_TRY(drawSky(p, true));
                end();
            }
            select(_city);
            _probe->finishColorImage(cmd, _subresources, batchBarriers);
            return {};
        }

        Result<> captureStreet(const Params& p)
        {
            // Reuse the full-resolution HDR and depth targets. Only filtered reflections
            // survive each local capture. Leave the global street in the source cube.
            _localReady = false;
            if (activeProbeMode())
            {
                const float c = p.probeFrame.x, s = p.probeFrame.y;
                for (size_t i = 0; i < localProbes.size(); ++i)
                {
                    const auto& a = localProbes[i].center;
                    EX_TRY(captureProbe(p, {c * a.x - s * a.z, a.y, s * a.x + c * a.z}));
                    EX_TRY(filterSpecular(_localMaps[i]));
                    ++_localCaptures;
                }
                _localReady = true;
            }

            EX_TRY(captureProbe(p, {-8.f, 3.8f, 3.f}));
            _iblReady = false;
            if (useIBL())
                EX_TRY(bakeIBL());
            return {};
        }

        const char* coneBoundsName() const { return _cones.sphere ? "sphere" : "apex"; }
        const char* coneFormatName() const { return _cones.snorm ? "snorm8" : "float"; }
        uint32_t coneBytes() const { return _cones.words() * sizeof(uint32_t); }
        uint64_t coneSavings() const
        {
            return uint64_t(_coneCount) * (_cones.floatWords() * sizeof(uint32_t) - coneBytes());
        }

        const char* coneMode() const
        {
            if (!_masterCulling)
                return "disabled";
            if (_forceSingle)
                return _testCones ? "single" : "reference";
            return _testCones ? "materials" : "off";
        }

        bool usesMeshShader() const
        {
            return _submission == Submission::MeshShader || _submission == Submission::TaskShader;
        }

        bool usesMeshlets() const
        {
            return _submission == Submission::Meshlets || usesMeshShader();
        }

        // The selected path still uses bindless materials when Hi-Z is switched off.
        bool supportsOcclusion() const
        {
            return _submission == Submission::HiZ || _submission == Submission::Temporal || usesMeshlets();
        }

        bool useSpd() const
        {
            return _canSpd && _requestSpd;
        }

        bool usesBindless() const
        {
            return _submission == Submission::Bindless || supportsOcclusion();
        }

        void beginFramePass(std::initializer_list<Texture*> colors, Texture* depth, bool load = false)
        {
            if (_autoLayouts)
                beginPrepared(colors, depth, load);
            else
                begin(colors, depth, load);
        }

        void beginCity(const Params& p, bool load = false)
        {
            clearColor(0, 0, 0, 0);
            const auto& g = _targets->gbuffer;
            if (usesGBuffer())
                beginFramePass({g[0], g[1], g[2]}, _targets->depth, load);
            else if (needsSurfaceData())
                beginFramePass({g[0], g[1], g[2], lightingTarget()}, _targets->depth, load);
            else
                beginFramePass({_targets->hdr}, _targets->depth, load);
            if (!usesGBuffer())
                bindEnvironment();
            else
                bindings.cube = useWeather() ? _lampAtlas : _shadow;
            auto& surface = _submission == Submission::TaskShader   ? _taskSurface
                            : _submission == Submission::MeshShader ? _meshSurface
                            : usesBindless()                      ? _bindless
                                                                  : _surface;
            use(surface);
            surface.params = p;
            cameraFiltering(surface.params);
            if (useContacts() && !usesGBuffer())
                surface.params.sun.w = -1.f;
            // Bindless shading gets material flags from the table. The task stage uses these
            // spare uniforms for cone tests, the material override and the early/late counter index.
            if (usesMeshShader())
            {
                surface.params.material = vec4(_testCones && _masterCulling, _forceSingle, load, 0);
                // Exposure, bloom and haze are only read in separate post-processing passes.
                constexpr float tolerance = 4.f * std::numeric_limits<float>::epsilon();
                const float pad = _pixelPad + tolerance * float(std::max(_renderExtent.width, _renderExtent.height));
                surface.params.settings = vec4(float(_renderExtent.width), float(_renderExtent.height), pad, float(_meshletView));
            }
        }

        Result<> drawDirect(const Params& p, float focalPixels, Bistro::Visibility& visibility)
        {
            const auto& parts = cameraParts();
            _queue.Begin(vec3(p.eye), parts.size(), Render::QueueSubmission::Direct,
                         {_stableVP, Math::Frustum::NearNO, _stats.queue.frustumCulling, &_queueDebug});
            for (uint32_t i = 0; i < parts.size(); ++i)
            {
                const auto& part = parts[i];
                withFrustumBounds(part, [&](const auto& bounds)
                {
                    _queue.SubmitBounded(
                        {.material = part.material, .mesh = i, .dataIndex = i, .batchable = false},
                        bounds, part.bounds.center);
                });
            }

            beginCity(p);
            // Each primitive is tested independently. Only merge consecutive visible indices.
            const auto sameMaterial = [](const Render::RenderItem& a, const Render::RenderItem& b)
            { return a.material == b.material; };
            for (auto batch : _queue.Sorted(_stats.queue) | std::views::chunk_by(sameMaterial))
            {
                EX_TRY(bindMaterial(_surface, batch.front().material));
                uint32_t first = 0, count = 0;
                for (const auto& item : batch)
                {
                    const auto& part = parts[item.dataIndex];
                    visibility.visibleTriangles += part.count / 3;
                    // In material mode a single coarse visibility test can cover many primitives.
                    for (const auto& primitive :
                         std::span(_primitives).subspan(part.primitiveStart, part.primitiveCount))
                    {
                        unsigned level = 0;
                        if (_autoLod && primitive.lods.front().count)
                        {
                            level = Geometry::SelectLod(primitive.lods, lodDistance(primitive, vec3(p.eye)),
                                                        focalPixels, cameraPixelBudget());
                        }
                        ++visibility.levels[level];
                        const auto range = level ? primitive.lods[level - 1]
                                                 : Geometry::LodRange{primitive.first, primitive.count};
                        if (count && first + count != range.first)
                        {
                            drawIndexedBound(count, 1, first, 0);
                            ++visibility.draws;
                            count = 0;
                        }
                        if (!count)
                            first = range.first;
                        count += range.count;
                        visibility.triangles += range.count / 3;
                    }
                }
                drawIndexedBound(count, 1, first, 0);
                ++visibility.draws;
            }
            return {};
        }

        Result<> cullOccluders(Bistro::IndirectFrame& slot)
        {
            _occluders.params = _cull.params;
            bindings = {.vertices = _gpuGroups, .instances = _gpuPrimitives, .extra = slot.occluders,
                        .auxiliary = slot.earlyCounters};
            using Access = PassInspector::Access;
            bindings.storageAccess = {Access::Input, Access::Input, Access::Target, Access::Target};
            bindings.sync = _compiledBuffers ? ComputeSync::BufferGraph : ComputeSync::Global;
            EX_TRY(run(_occluders, uint32_t(_groups.size())));
            if (slot.profile.enabled)
                EX_TRY(gpuCheckpoint(cmd)); // Depth commands, before the occluder draw.
            return {};
        }

        Result<> drawOccluders(const Params& p, Bistro::IndirectFrame& slot)
        {
            beginFramePass({}, _targets->depth);
            bindings = {.vertices = _gpuMaterials};
            use(_depthOnly);
            _depthOnly.params = p;
            cameraFiltering(_depthOnly.params);
            EX_TRY(bindDraw());
            issueIndirect(cmd, slot.occluders->handle(), 0, uint32_t(_primitives.size()),
                          sizeof(VkDrawIndexedIndirectCommand));
            ++_stats.drawCalls;
            end();
            if (!_autoLayouts)
                sample(_targets->depth);
            return {};
        }

        // Allocate on first use during warmup, and retain both targets when switching in the panel.
        Result<> preparePyramid(bool spd)
        {
            auto& target = spd ? _targets->atlas : _targets->pyramid;
            if (target)
                return {};

            const VkExtent2D half{(_renderExtent.width + 1) / 2, (_renderExtent.height + 1) / 2};
            const auto levels = std::bit_width(std::max(half.width, half.height));
            const VkExtent2D atlas{half.width + (half.width + 1) / 2, half.height + levels};
            target = &images.emplace_back();
            EX_TRY(target->init(_device, _deviceMemoryProperties, spd ? atlas : half, VK_FORMAT_R32_SFLOAT,
                                1, VK_SAMPLE_COUNT_1_BIT, spd ? 1u : levels,
                                imageBarriers, VK_IMAGE_USAGE_STORAGE_BIT));
            target->nearest = true;
            _profiler.memory.targets += target->allocationBytes();
            return {};
        }

        Result<> buildPyramid(bool reflections = false, size_t only = SIZE_MAX)
        {
            // Culling reads maximum depth before the late draws. SSR can now reuse
            // the mip allocation for minimum depth from the complete camera image.
            const bool spd = !reflections && useSpd();
            if (!_autoLayouts)
                EX_TRY(preparePyramid(spd));
            if (spd)
            {
                if (!_autoLayouts)
                    _targets->atlas->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
                Inputs inputs{.vertices = _spdScratch, .textures = {_targets->depth}, .output = _targets->atlas};
                EX_TRY(dispatch("BistroSpd.comp", inputs, {}, (_renderExtent.width + 63) / 64,
                                (_renderExtent.height + 63) / 64));
                if (!_autoLayouts)
                    sample(_targets->atlas);
                return {};
            }

            auto* pyramid = _targets->pyramid;
            if (!_autoLayouts && _subresources && _pyramidPlan.steps.size() != pyramid->levels)
            {
                EX_ASSIGN(_pyramidPlan, Bistro::PyramidGraph::reduce(pyramid->levels));
                std::printf("Bistro pyramid graph | levels=%u edges=%zu\n", pyramid->levels, _pyramidPlan.edges);
            }
            const auto first = only == SIZE_MAX ? 0u : uint32_t(only);
            const auto last = only == SIZE_MAX ? pyramid->levels : first + 1;
            if (!_autoLayouts && !first)
                pyramid->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            for (uint32_t i = first; i < last; ++i)
            {
                const auto* step = !_autoLayouts && _subresources ? &_pyramidPlan.steps[i] : nullptr;
                const uint32_t level = step ? step->pass.output.range.mip : i;
                if (step)
                    for (auto slice : step->sampleBefore)
                        pyramid->publishMip(cmd, slice.mip);
                Inputs inputs{};
                inputs.textures[0] = level ? _targets->pyramid : _targets->depth;
                if (level)
                    inputs.inputMip = step ? step->pass.inputs[0].range.mip : level - 1;
                inputs.output = _targets->pyramid;
                inputs.outputLevel = level;
                inputs.sync = _autoLayouts || step ? ComputeSync::ImageTransition : ComputeSync::SampleNextMip;
                const VkExtent2D size{std::max(1u, pyramid->extent.width >> level),
                                      std::max(1u, pyramid->extent.height >> level)};
                EX_TRY(dispatch(reflections ? "BistroSSRDepth.comp" : "BistroReduce.comp",
                                inputs, {}, (size.width + 7) / 8,
                                (size.height + 7) / 8));
            }
            if (!_autoLayouts && last == pyramid->levels)
                sample(pyramid);
            return {};
        }

        Result<> prepareDepth(const Params& p, Bistro::IndirectFrame* slot)
        {
            if (slot)
            {
                EX_TRY(cullOccluders(*slot));
                EX_TRY(drawOccluders(p, *slot));
            }
            EX_TRY(gpuCheckpoint(cmd));
            if (slot)
                EX_TRY(buildPyramid());
            EX_TRY(gpuCheckpoint(cmd));
            return {};
        }

        size_t historyWriteBytes() const
        {
            return _packedHistory ? _batchMaterials.size() * sizeof(Bistro::CullGroup::sphere)
                                  : _meshletCount * sizeof(uint32_t);
        }

        struct TemporalShaders
        {
            const char *early, *late, *spd;
        };

        const TemporalShaders& temporalShaders() const
        {
            static constexpr TemporalShaders primitives{
                "BistroEarly.comp", "BistroLate.comp", "BistroLateSpd.comp"};
            static constexpr TemporalShaders indexed{
                "BistroMeshlets_early.comp", "BistroMeshlets_late.comp", "BistroMeshlets_spd.comp"};
            static constexpr TemporalShaders mesh{
                "BistroMesh_early.comp", "BistroMesh_late.comp", "BistroMesh_spd.comp"};
            static constexpr TemporalShaders indexedPacked{
                "BistroMeshlets_early_packed.comp", "BistroMeshlets_late_packed.comp", "BistroMeshlets_spd_packed.comp"};
            static constexpr TemporalShaders meshPacked{
                "BistroMesh_early_packed.comp", "BistroMesh_late_packed.comp", "BistroMesh_spd_packed.comp"};

            if (!usesMeshlets())
                return primitives;
            if (usesMeshShader())
                return _packedHistory ? meshPacked : mesh;
            return _packedHistory ? indexedPacked : indexed;
        }

        Result<> prepareIndirectFrame(const Params& p, float focalPixels)
        {
            auto& slot = _indirectFrames[_frameIndex];
            const Render::QueueFrustum frustum(_stableVP, Math::Frustum::NearNO, _stats.queue.frustumCulling,
                                               &_queueDebug);
            if (frustum.debug)
            {
                // Only the optional CPU inspector needs a copy of the visibility test.
                for (const auto& part : cameraParts())
                    withFrustumBounds(part, [&](const auto& bounds)
                    {
                        const bool visible = Math::Frustum::Visible(*frustum.planes, mat4(1), bounds);
                        frustum.debug->Record(mat4(1), bounds, visible);
                    });
            }
            slot.meshlets = usesMeshlets();
            slot.taskShader = _submission == Submission::TaskShader;
            slot.meshShader = _submission == Submission::MeshShader || slot.taskShader;
            slot.triangleStats = slot.meshShader && _triangleMode == 2;
            slot.byMaterial = _byMaterial && !slot.meshlets;
            slot.compact = usesBindless() || _submission == Submission::Compact;
            // Keep the submission path and its material table when bypassing the depth pyramid.
            const bool occlusion = _masterCulling && _occlusionEnabled;
            slot.hiz = _submission == Submission::HiZ && occlusion;
            slot.temporal = (_submission == Submission::Temporal || slot.meshlets) && occlusion;
            slot.profile = {_profileCulling, usesBindless(), slot.hiz, slot.temporal};
            slot.meshQueryCount = slot.meshShader && _run.submitted < _run.warmup + _run.samples
                                      ? _meshQueries.reset(cmd, _frameIndex, slot.temporal)
                                      : 0;
            const uint32_t culling = frustum.cull ? 1u + uint32_t(activeFrustumBounds()) : 0u;
            _cull.params = {frustum.planes.value_or(Math::Frustum::Planes{}), vec4(vec3(p.eye), focalPixels),
                            cameraPixelBudget(), culling, uint32_t(slot.byMaterial),
                            uint32_t(_historyValid), _stableVP, ivec2(_renderExtent.width, _renderExtent.height), _hizMode,
                            uint32_t(_sphereLod), {cameraNear, cameraFar}, uint32_t(_hizBounds),
                            uint32_t(_occlusionScope), uint32_t(_batchMaterials.size()), uint32_t(_primitives.size())};
            _cull.params.windMargin = windMargin();
            if (culling == 3u)
            {
                // Undo the side-plane normalization once per camera. For each axis the two
                // normals have equal lengths. Use the larger value to cover roundoff.
                const auto rows = transpose(_stableVP);
                const auto scale = [&](int axis)
                {
                    return std::max(length(vec3(rows[3] + rows[axis])), length(vec3(rows[3] - rows[axis])));
                };
                _cull.params.sideScale = {scale(0), scale(1)};
            }

            return prepareCullingGraph(slot);
        }

        Result<> drawIndirect(const Params& p, Bistro::Visibility& visibility)
        {
            auto& slot = _indirectFrames[_frameIndex];
            if (_compiledBuffers)
                EX_TRY(recordCullingGraph(p, slot, visibility));
            else if (slot.temporal)
            {
                EX_TRY(drawManualStream(p, slot, visibility, Stream::Early));
                end();
                sample(_targets->depth);
                EX_TRY(gpuCheckpoint(cmd));
                EX_TRY(buildPyramid());
                EX_TRY(gpuCheckpoint(cmd));

                // Mesh workgroups still read the visible list after the indirect command is fetched.
                barrier(
                    VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                        (slot.meshShader ? VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT : 0) |
                        (slot.taskShader ? VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT : 0),
                    VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                        (slot.meshShader ? VK_ACCESS_2_SHADER_READ_BIT : 0) |
                        (slot.taskShader || slot.triangleStats ? VK_ACCESS_2_SHADER_WRITE_BIT : 0),
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                if (slot.meshlets && _occlusionScope != 0)
                    EX_TRY(cullParents());
                EX_TRY(drawManualStream(p, slot, visibility, Stream::Late));
            }
            else
            {
                EX_TRY(prepareDepth(p, slot.hiz ? &slot : nullptr));
                EX_TRY(drawManualStream(p, slot, visibility, Stream::Single));
            }
            finishIndirect(slot);
            return {};
        }

        void finishIndirect(Bistro::IndirectFrame& slot)
        {
            if (!_run.finished)
            {
                _run.temporal = slot.temporal;
                _run.occlusion = slot.hiz || slot.temporal;
            }
            _historyValid = slot.temporal;
            slot.pending = true;
        }

        using Stream = CullingGraph::Stream;

        CullingGraph::Sizes commandSizes(const Bistro::IndirectFrame& slot) const
        {
            if (!_poolCommands)
                return {};
            constexpr VkDeviceSize stride = sizeof(VkDrawIndexedIndirectCommand);
            const VkDeviceSize capacity = slot.meshlets ? _meshletCount : _primitives.size();
            const VkDeviceSize batches = slot.meshlets ? _batchMaterials.size() : _groups.size();
            // The compact count follows the last primitive. Mesh gather writes
            // uvec2 entries behind the header and both sets of counters.
            const auto gathered = slot.meshShader ? CullingGraph::visible.offset + capacity * sizeof(uvec2) :
                                                   (capacity + 1) * stride;
            return {(capacity + (slot.compact ? batches : 0)) * stride, gathered,
                    _primitives.size() * stride, addressUsage()};
        }

        Result<> prepareCullingGraph(const Bistro::IndirectFrame& slot)
        {
            const bool history = slot.temporal && slot.meshlets;
            const CullingGraph::Key key{usesBindless(), slot.hiz, slot.temporal, history && _occlusionScope != 0,
                                        history && _packedHistory, slot.meshShader, slot.taskShader, slot.triangleStats, _subresources};
            const auto sizes = commandSizes(slot);
            if (_cullingKey == key && _commandSizes == sizes)
                return {};
            if (_compiledBuffers)
            {
                EX_ASSIGN(_cullingPlan, CullingGraph::compile(key, sizes));
                if (!_unified)
                    _bufferOwners.clear();
                std::printf("Bistro Buffer graph compiled | passes=%zu edges=%zu barriers=%zu\n",
                            _cullingPlan.steps.size(), _cullingPlan.edges, _cullingPlan.bufferBarriers);
            }
            else
                std::puts("Bistro Buffer graph manual");
            _commandSizes = sizes;
            _cullingKey = key;
            return {};
        }

        static const char* bufferName(size_t slot)
        {
            constexpr const char* names[]{"Groups", "Primitives", "Commands", "Gathered", "Counters",
                                          "Early counters", "Occluders", "Readback", "Histogram"};
            static_assert(std::size(names) == FrameGraph::Histogram + 1);
            return names[slot];
        }

        GraphMemoryProfiler::Owners describeBuffers(const TransientBufferPool& pool) const
        {
            const auto pass = [&](size_t index)
            {
                return _unified ? passName(_framePlan.steps[index].pass.op) :
                                  CullingGraph::name(_cullingPlan.steps[index].pass.op.action);
            };
            auto owners = std::make_shared<GraphMemoryProfiler::Bindings>();
            for (size_t i = 0; i < pool.requests().size(); ++i)
            {
                const auto& request = pool.requests()[i];
                for (const auto& segment : request.segments)
                {
                    const auto& range = segment.range;
                    owners->push_back({pool.allocations() == 1 ? 0 : i, pool.layout().offsets[i] + range.offset,
                                       range.end(request.bytes) - range.offset, bufferName(request.slot),
                                       segment.first, segment.last, pass(segment.first), pass(segment.last)});
                }
            }
            return owners;
        }

        Result<> bindCommandPool(Bistro::IndirectFrame& slot)
        {
            using G = CullingGraph;
            using Change = TransientBufferCache::Change;
            const bool direct = _submission == Submission::Direct;
            const bool pinned = !direct && ((slot.hiz && (inspectingImage("Occluder commands") || inspectingBuffers())) ||
                                (_unified && useAutoExposure() && (inspectingBuffers() ||
                                 inspectingImage("Indirect commands") || inspectingImage("Gathered commands"))));
            const bool reuse = _reuseCommands && !pinned;
            static const std::vector<GraphTransientBuffer> empty;
            const auto& requests = direct ? empty : _unified ? _framePlan.transientBuffers : _cullingPlan.transientBuffers;
            const auto& stats = _commandPools.stats();
            const auto before = stats.resident;
            const auto evictions = stats.evictions;
            Change change{};
            EX_ASSIGN(change, _commandPools.bind(_frameIndex, _device, _deviceMemoryProperties,
                                                  requests, reuse, _graphTimeline.issued,
                                                  [this](VkDeviceSize bytes) { balanceGraphMemory(bytes); }));
            // Pass names can change even when the allocator reuses identical byte ranges.
            if (_bufferOwners.size() != frameCount())
                _bufferOwners.resize(frameCount());
            auto& owners = _bufferOwners[_frameIndex];
            if (requests.empty())
                owners.reset();
            else if (!owners || change != Change::Unchanged)
                owners = describeBuffers(_commandPools[_frameIndex]);

            if (change == Change::Unchanged && stats.evictions == evictions)
                return {};

            _profiler.memory.geometry = _profiler.memory.geometry - before + stats.resident;
            std::printf("Bistro buffer budget %s | frameSlot=%u limit=%llu active=%llu resident=%llu idle=%llu "
                        "hits=%zu evicted=%zu freed=%llu created=%d reused=%d released=%d\n",
                        _memoryManager.buffers.mode(), unsigned(_frameIndex), _commandLimit, stats.resident - stats.idle,
                        stats.resident, stats.idle, stats.hits, stats.evictions, stats.freed,
                        int(change == Change::Created), int(change == Change::Reused), int(change == Change::Released));
            if (change == Change::Unchanged)
                return {};
            if (change == Change::Released)
            {
                slot.commands = slot.gathered = slot.occluders = nullptr;
                return {};
            }

            auto& pool = _commandPools[_frameIndex];
            const auto& layout = pool.layout();
            slot.commands = pool.find(G::Commands);
            slot.occluders = pool.find(G::Occluders);
            slot.gathered = pool.find(G::Gathered);
            std::printf("Bistro buffer pool | frameSlot=%u buffers=%zu blocks=%zu separate=%llu bytes=%llu "
                        "saved=%llu handoffs=%zu pinned=%d\n", unsigned(_frameIndex), requests.size(),
                        pool.allocations(), layout.separate, layout.bytes, layout.separate - layout.bytes,
                        layout.handoffs.size(), int(pinned));
            for (size_t i = 0; i < requests.size(); ++i)
                std::printf("Bistro buffer binding | slot=%zu offset=%llu bytes=%llu\n",
                            requests[i].slot, layout.offsets[i], requests[i].bytes);
            return {};
        }

        void cullingGraphPanel() const
        {
            if (_poolCommands && !_indirectFrames.empty())
            {
                const auto& stats = _commandPools.stats();
                ImGui::TextDisabled("Buffer cache |   %.2f MiB resident   %zu hits   %zu evicted",
                                    Bistro::VideoMemory::mib(stats.resident), stats.hits, stats.evictions);
                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::Text("Budget   %s", _memoryManager.buffers.mode());
                    if (_commandLimit != UINT64_MAX)
                        ImGui::Text("Limit   %.2f MiB", Bistro::VideoMemory::mib(_commandLimit));
                    ImGui::Text("Active slots   %llu B   Idle   %llu B", stats.resident - stats.idle, stats.idle);
                    ImGui::Text("Freed   %llu B", stats.freed);
                    if (stats.resident > _commandLimit)
                        ImGui::TextUnformatted("Over budget. Active frame slots stay resident.");
                    ImGui::EndTooltip();
                }
            }
            if (_submission == Submission::Direct)
                return;
            if (!_compiledBuffers)
            {
                ImGui::TextDisabled("Buffer graph   |   Manual");
                return;
            }
            if (_poolCommands && _commandPools.bound(_frameIndex))
            {
                const auto& pool = _commandPools[_frameIndex];
                const auto& block = pool.layout();
                if (block.bytes)
                {
                    ImGui::TextDisabled("Buffer pool  |  Blocks %zu   %llu B   Saved %llu B",
                                        pool.allocations(), block.bytes, block.separate - block.bytes);
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::BeginTooltip();
                        ImGui::Text("Frame slot %u   /   Alias barriers %zu", unsigned(_frameIndex), block.handoffs.size());
                        for (size_t i = 0; i < pool.requests().size(); ++i)
                        {
                            const auto& request = pool.requests()[i];
                            ImGui::Text("%-14s [%llu, %llu)", bufferName(request.slot), block.offsets[i],
                                        block.offsets[i] + request.bytes);
                        }
                        ImGui::EndTooltip();
                    }
                }
            }
            if (!ImGui::TreeNode("Buffer graph", "Buffer graph   |   %zu passes   %zu edges   %zu barriers",
                                 _cullingPlan.steps.size(), _cullingPlan.edges, _cullingPlan.bufferBarriers))
                return;
            for (const auto& step : _cullingPlan.steps)
            {
                const auto op = step.pass.op;
                ImGui::Text("%-6s %-15s Ranges %zu   Barriers %zu",
                            op.stream == Stream::Early ? "Early" : op.stream == Stream::Late ? "Late" : "",
                            CullingGraph::name(op.action), step.pass.buffers.size(), step.bufferBefore.size());
                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted("Declared buffer ranges in bytes");
                    ImGui::Separator();
                    for (const auto& use : step.pass.buffers)
                    {
                        const auto& range = use.range;
                        const char* mode = use.scope.writes() ? (use.scope.reads() ? "R/W" : "W") : "R";
                        ImGui::Text("%-14s v%zu  %-3s", bufferName(use.slot), use.version, mode);
                        ImGui::SameLine();
                        if (range.bytes == VK_WHOLE_SIZE)
                            ImGui::Text("[%llu, end)", range.offset);
                        else
                            ImGui::Text("[%llu, %llu)", range.offset, range.offset + range.bytes);
                    }
                    ImGui::EndTooltip();
                }
            }
            ImGui::TreePop();
        }

        void aliasHandoff(size_t index)
        {
            const auto& handoffs = _commandPools[_frameIndex].layout().handoffs;
            if (const auto it = handoffs.find(index); it != handoffs.end())
            {
                const auto& b = it->second;
                barrier(b.srcStageMask, b.srcAccessMask, b.dstStageMask, b.dstAccessMask);
            }
        }

        auto frameBuffers(const Bistro::IndirectFrame& slot)
        {
            return std::array<Buffer*, FrameGraph::BufferCount>{
                slot.meshlets ? _meshletGroups : _gpuGroups, slot.meshlets ? _meshlets : _gpuPrimitives,
                slot.commands, slot.gathered, slot.counters, slot.earlyCounters, slot.occluders, slot.meshCounters,
                _histogram, _exposureHistory, _exposureSlots[_frameIndex].buffer};
        }

        Result<> recordCullingGraph(const Params& p, Bistro::IndirectFrame& slot, Bistro::Visibility& visibility)
        {
            if (_poolCommands)
                EX_TRY(bindCommandPool(slot));
            const auto slots = frameBuffers(slot);
            if (!slot.temporal && !slot.hiz)
                EX_TRY(prepareDepth(p, nullptr));
            for (size_t i = 0; i < _cullingPlan.steps.size(); ++i)
            {
                const auto& step = _cullingPlan.steps[i];
                if (_poolCommands)
                    aliasHandoff(i);
                EX_TRY(recordBufferBarriers(step, slots));
                EX_TRY(recordCullingStep(step.pass.op, p, slot, visibility));
            }
            return {};
        }

        Result<> recordCullingStep(CullingGraph::Op op, const Params& p, Bistro::IndirectFrame& slot,
                                   Bistro::Visibility& visibility)
        {
            static_assert(sizeof(Bistro::MeshCounters) == CullingGraph::counters.bytes);
            static_assert(sizeof(uvec4) == CullingGraph::counters.offset);
            using Action = CullingGraph::Action;
            const auto [action, stream] = op;
            switch (action)
            {
                case Action::DepthCull:
                    EX_TRY(cullOccluders(slot));
                    break;
                case Action::DepthDraw:
                    EX_TRY(drawOccluders(p, slot));
                    EX_TRY(gpuCheckpoint(cmd));
                    if (!_unified)
                    {
                        EX_TRY(buildPyramid());
                        EX_TRY(gpuCheckpoint(cmd));
                    }
                    break;
                case Action::Parents:
                    EX_TRY(cullParents());
                    break;
                case Action::Cull:
                    EX_TRY(cullStream(slot, stream));
                    break;
                case Action::Gather:
                    EX_TRY(gatherStream(slot, stream));
                    break;
                case Action::Draw:
                    EX_TRY(drawStream(p, slot, visibility, stream));
                    end(); // Buffer barriers must be recorded outside dynamic rendering.
                    if (stream == Stream::Early)
                    {
                        if (!_autoLayouts)
                            sample(_targets->depth);
                        EX_TRY(gpuCheckpoint(cmd));
                        if (!_unified)
                        {
                            EX_TRY(buildPyramid());
                            EX_TRY(gpuCheckpoint(cmd));
                        }
                    }
                    break;
                case Action::Copy:
                    copyMeshCounters(slot);
                    break;
                case Action::Host:
                    // The CPU consumes the mapped summaries after the frame slot fence.
                    break;
            }
            return {};
        }

        void copyMeshCounters(const Bistro::IndirectFrame& slot)
        {
            const VkBufferCopy copy{sizeof(uvec4), 0, slot.meshCounters->size()};
            ResourceEvents::copy(cmd, slot.gathered->handle(), slot.meshCounters->handle(), copy);
            vkCmdCopyBuffer(cmd, slot.gathered->handle(), slot.meshCounters->handle(), 1, &copy);
        }

        Result<> cullParents()
        {
            bindings = {.vertices = _meshletGroups, .textures = {useSpd() ? _targets->atlas : _targets->pyramid}};
            bindings.sync = _compiledBuffers ? ComputeSync::BufferGraph : ComputeSync::Global;
            bindings.storageAccess[0] = PassInspector::Access::ReadWrite;
            _cull.shader = useSpd() ? "BistroParentsSpd.comp" : "BistroParents.comp";
            return run(_cull, std::min(65535u, (_cull.params.parentCount + 63) / 64));
        }

        const char* cullShader(const Bistro::IndirectFrame& slot, Stream stream) const
        {
            if (stream == Stream::Early)
                return temporalShaders().early;
            if (stream == Stream::Late)
                return useSpd() ? temporalShaders().spd : temporalShaders().late;
            if (slot.meshShader)
                return "BistroMesh_compact.comp";
            if (slot.meshlets)
                return "BistroMeshlets_compact.comp";
            if (slot.hiz)
                return useSpd() ? "BistroHiZSpd.comp" : "BistroHiZ.comp";
            return slot.compact ? "BistroCompact.comp" : "BistroCull.comp";
        }

        Result<> cullStream(Bistro::IndirectFrame& slot, Stream stream)
        {
            _cull.shader = cullShader(slot, stream);
            auto* groups = slot.meshlets ? _meshletGroups : _gpuGroups;
            const auto batches = uint32_t(slot.meshlets ? _batchMaterials.size() : _groups.size());
            bindings = {.vertices = groups, .instances = slot.meshlets ? _meshlets : _gpuPrimitives,
                        .extra = slot.commands,
                        .auxiliary = stream == Stream::Early ? slot.earlyCounters : slot.counters};
            if (slot.hiz || stream == Stream::Late)
                bindings.textures[0] = useSpd() ? _targets->atlas : _targets->pyramid;
            using Access = PassInspector::Access;
            const bool packed = slot.meshlets && _packedHistory;
            bindings.storageAccess = {stream == Stream::Late && packed ? Access::ReadWrite : Access::Input,
                                      stream == Stream::Late && !packed ? Access::ReadWrite : Access::Input,
                                      Access::Target, Access::Target};
            bindings.sync = _compiledBuffers ? ComputeSync::BufferGraph : ComputeSync::Global;
            EX_TRY(run(_cull, batches));
            if (slot.profile.enabled)
                EX_TRY(gpuCheckpoint(cmd)); // Visibility, LOD and local command generation.
            return {};
        }

        // Both graph modes report the same shader footprints. Gather only clears
        // counters on the first stream. Draw reads header/list and may update counters.
        void describeMeshStream(bool gather, bool late, bool stats)
        {
            using Access = PassInspector::Access;
            using G = CullingGraph;
            static constexpr StorageRange writes[]{
                {G::header.offset, G::header.bytes, Access::Target},
                {G::visible.offset, G::visible.bytes, Access::Target},
                {G::counters.offset, G::counters.bytes, Access::Target}};
            static constexpr StorageRange reads[]{
                {G::header.offset, G::header.bytes, Access::Input},
                {G::visible.offset, G::visible.bytes, Access::Input},
                {G::counters.offset, G::counters.bytes, Access::ReadWrite}};
            bindings.rangeBinding = gather ? 3 : 4;
            bindings.storageRanges = {gather ? writes : reads, (gather ? !late : stats) ? 3u : 2u};
        }

        Result<> gatherStream(Bistro::IndirectFrame& slot, Stream stream)
        {
            using Access = PassInspector::Access;
            auto* groups = slot.meshlets ? _meshletGroups : _gpuGroups;
            const auto batches = uint32_t(slot.meshlets ? _batchMaterials.size() : _groups.size());
            const auto capacity = slot.meshlets ? _meshletCount : uint32_t(_primitives.size());
            _gather.shader = slot.taskShader   ? "BistroTaskGather.comp"
                             : slot.meshShader ? "BistroMeshGather.comp"
                                               : "BistroGather.comp";
            _gather.params = uvec4(capacity, stream == Stream::Late, _taskGroupSize, 0);
            bindings = {.vertices = groups, .instances = slot.commands, .extra = slot.gathered};
            bindings.storageAccess = {Access::Input, Access::Input, Access::Target};
            bindings.sync = _compiledBuffers ? ComputeSync::BufferGraph : ComputeSync::Global;
            if (slot.meshShader)
                describeMeshStream(true, stream == Stream::Late, false);
            EX_TRY(run(_gather, batches));
            if (slot.profile.enabled)
                EX_TRY(gpuCheckpoint(cmd)); // Global indirect stream, before rasterization.
            return {};
        }

        Result<> drawManualStream(const Params& p, Bistro::IndirectFrame& slot, Bistro::Visibility& visibility,
                                  Stream stream)
        {
            EX_TRY(cullStream(slot, stream));
            if (usesBindless())
                EX_TRY(gatherStream(slot, stream));
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            return drawStream(p, slot, visibility, stream);
        }

        Result<> drawStream(const Params& p, Bistro::IndirectFrame& slot, Bistro::Visibility& visibility,
                            Stream stream)
        {
            const bool bindless = usesBindless();
            const auto capacity = slot.meshlets ? _meshletCount : uint32_t(_primitives.size());
            bindings = {};

            beginCity(p, stream == Stream::Late);
            constexpr uint32_t stride = sizeof(VkDrawIndexedIndirectCommand);
            if (bindless)
            {
                bindings.vertices = _gpuMaterials;
                bindings.textures[4] = _shadow;
                if (slot.meshShader)
                {
                    bindings.instances = _city.streams[0];
                    bindings.extra = _meshData;
                    bindings.auxiliary = slot.gathered;
                    describeMeshStream(false, stream == Stream::Late, slot.taskShader || slot.triangleStats);
                    using Access = PassInspector::Access;
                    bindings.storageAccess = {Access::Input, Access::Input, Access::Input,
                                              slot.taskShader || slot.triangleStats ? Access::ReadWrite : Access::Input};
                }
                EX_TRY(bindDraw());
                const auto commands = slot.gathered->handle();
                if (slot.meshShader)
                {
                    const uint32_t query = _frameIndex * 2 + (stream == Stream::Late);
                    if (slot.meshQueryCount)
                        vkCmdBeginQuery(cmd, _meshQueries.pool, query, 0);
                    issueMeshIndirect(_drawMesh, cmd, commands, 0, 1, sizeof(VkDrawMeshTasksIndirectCommandEXT));
                    if (slot.meshQueryCount)
                        vkCmdEndQuery(cmd, _meshQueries.pool, query);
                }
                else
                    issueIndirectCount(cmd, commands, 0, commands, VkDeviceSize(capacity) * stride,
                                       capacity, stride);
                ++visibility.draws;
                ++_stats.drawCalls;
                return {};
            }

            for (size_t i = 0; i < _groups.size(); ++i)
            {
                const auto& group = _groups[i];
                EX_TRY(bindMaterial(_surface, group.material));
                if (slot.compact)
                {
                    const VkDeviceSize countOffset = (_primitives.size() + i) * stride;
                    issueIndirectCount(cmd, slot.commands->handle(),
                                       VkDeviceSize(group.primitiveStart) * stride,
                                       slot.commands->handle(), countOffset,
                                       group.primitiveCount, stride);
                    ++visibility.draws;
                    ++_stats.drawCalls;
                    continue;
                }

                uint32_t first = group.primitiveStart;
                uint32_t remaining = group.primitiveCount;
                while (remaining)
                {
                    const auto count = std::min(remaining, _maxIndirectCount);
                    issueIndirect(cmd, slot.commands->handle(), VkDeviceSize(first) * stride,
                                  count, stride);
                    ++visibility.draws;
                    ++_stats.drawCalls;
                    first += count;
                    remaining -= count;
                }
            }
            return {};
        }

        void shadowViewport(VkRect2D rect)
        {
            const VkViewport viewport{float(rect.offset.x), float(rect.offset.y), float(rect.extent.width),
                                      float(rect.extent.height), 0.f, 1.f};
            vkCmdSetViewport(cmd, 0, 1, &viewport);
            vkCmdSetScissor(cmd, 0, 1, &rect);
        }

        enum class Casters
        {
            All,
            Static,
            Dynamic
        };

        Result<Texture*> shadowAtlas(uint32_t width)
        {
            if (width == shadowSize)
                return texture({width, shadowSize}, VK_FORMAT_D32_SFLOAT);

            constexpr auto transfer = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            auto& target = images.emplace_back();
            EX_TRY(target.init(_device, _deviceMemoryProperties, {width, shadowSize}, VK_FORMAT_D32_SFLOAT,
                               1, VK_SAMPLE_COUNT_1_BIT, 1, imageBarriers, transfer));
            return &target;
        }

        Result<> drawCascade(const Params& p, size_t index, Casters casters)
        {
            constexpr auto size = Bistro::CascadedShadows::tileSize;
            const VkRect2D rect{{int(shadowSize), int(index * size)}, {size, size}};
            if (casters != Casters::Dynamic)
            {
                const VkClearRect clear{rect, 0, 1};
                VkClearAttachment depth{};
                depth.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                depth.clearValue.depthStencil.depth = 1.f;
                ResourceEvents::clear(cmd, 4);
                vkCmdClearAttachments(cmd, 1, &depth, 1, &clear);
            }
            shadowViewport(rect);
            const auto projection = Bistro::CascadedShadows::projection(p.lightVP, p.cascades[index]);
            return drawShadowCasters(p, projection, casters);
        }

        Result<> drawShadowCasters(const Params& p, const mat4& projection, Casters casters = Casters::All)
        {
            _sunPass.params = p;
            _sunPass.params.lightVP = projection;
            // Keep off-camera occluders. Only reject bounds outside the light frustum.
            const auto planes = Math::Frustum::ExtractPlanes(_sunPass.params.lightVP, Math::Frustum::NearZO);
            for (const auto& group : _groups)
            {
                const bool foliage = _materials[group.material].foliage;
                if (casters != Casters::All && foliage != (casters == Casters::Dynamic))
                    continue;
                if (!Math::Frustum::Visible(planes, mat4(1), sweptBox(group)))
                    continue;

                bool bound = false;
                uint32_t first = 0, count = 0;
                for (const auto& part : std::span(_primitives).subspan(group.primitiveStart, group.primitiveCount))
                {
                    if (!Math::Frustum::Visible(planes, mat4(1), sweptBox(part)))
                        continue;
                    // A material can span the whole street without any visible primitive in this tile.
                    if (!bound)
                    {
                        _sunPass.params.material.x = float(foliage);
                        bindings.textures[0] = _materials[group.material].albedo;
                        EX_TRY(bindDraw());
                        bound = true;
                    }
                    if (count && first + count != part.first)
                    {
                        drawIndexedBound(count, 1, first, 0);
                        count = 0;
                    }
                    if (!count)
                        first = part.first;
                    count += part.count;
                }
                if (count)
                    drawIndexedBound(count, 1, first, 0);
            }
            return {};
        }

        Result<> bakeLocalShadows(const Params& p)
        {
            bindings = {};
            begin({}, _lampAtlas);
            use(_sunPass);
            constexpr auto size = LocalShadows::tileSize;
            const auto lampHeight = _lampAtlas->extent.height - (_hasShelter ? Bistro::Weather::tile : 0);
            const auto rows = lampHeight / size;
            for (size_t i = 0; i < rows; ++i)
            {
                const auto faces = LocalShadows::projections(p.lamps[i]);
                for (size_t face = 0; face < faces.size(); ++face)
                {
                    shadowViewport({{int(face * size), int(i * size)}, {size, size}});
                    EX_TRY(drawShadowCasters(p, faces[face]));
                }
            }
            if (_hasShelter)
            {
                constexpr auto side = Bistro::Weather::tile;
                shadowViewport({{0, int(lampHeight)}, {side, side}});
                EX_TRY(drawShadowCasters(p, p.rainVP));
            }
            end();
            sample(_lampAtlas);
            bindings = {};
            _local.ready = true;
            ++_local.builds;
            return {};
        }

        Result<> restoreStaticCascades(const Params& p, bool measuring)
        {
            constexpr auto size = Bistro::CascadedShadows::tileSize;
            static_assert(size * Bistro::CascadedShadows::ends.size() == shadowSize);
            if (!_staticCascades)
            {
                EX_ASSIGN(_staticCascades, shadowAtlas(size));
                _profiler.memory.targets += _staticCascades->allocationBytes();
            }

            // Rasterize misses at the original atlas coordinates. Moving the viewport
            // to x = 0 in the cache can change subpixel coverage along shadow edges.
            if (_csm.staticTiles != p.cascades)
            {
                begin({}, _shadow, true);
                use(_sunPass);
                for (size_t i = 0; i < p.cascades.size(); ++i)
                {
                    if (_csm.staticTiles[i] == p.cascades[i])
                        continue;
                    EX_TRY(drawCascade(p, i, Casters::Static));
                    if (measuring)
                        ++_csm.staticUpdates[i];
                }
                end();
            }

            // One D32 copy per tile. Save freshly rendered depth or replace the previous
            // frame's moving shadows with the cached depth. Never touch the far map.
            for (size_t i = 0; i < p.cascades.size(); ++i)
            {
                const bool save = _csm.staticTiles[i] != p.cascades[i];
                auto* src = save ? _shadow : _staticCascades;
                auto* dst = save ? _staticCascades : _shadow;
                if (src->layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
                    src->transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                // Consecutive misses can write the same cache image in successive frames.
                if (i == 0 || dst->layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
                    dst->transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

                VkImageCopy copy{};
                copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
                copy.srcOffset = {save ? int(shadowSize) : 0, int(i * size), 0};
                copy.dstOffset = {save ? 0 : int(shadowSize), int(i * size), 0};
                copy.extent = {size, size, 1};
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::CopyRead, .image = src->handle()});
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::CopyWrite, .image = dst->handle()});
                vkCmdCopyImage(cmd, src->handle(), src->layout, dst->handle(), dst->layout, 1, &copy);
            }
            _csm.staticTiles = p.cascades;
            return {};
        }

        Result<> updateCascades(const Params& p)
        {
            if (useWind() || _csm.cached != p.cascades)
            {
                bindings = {};
                select(_city);
                const bool measuring = !_run.finished && _run.submitted >= _run.warmup &&
                                       _run.submitted < _run.warmup + _run.samples;
                const bool split = useShadowCache();
                if (split)
                    EX_TRY(restoreStaticCascades(p, measuring));

                begin({}, _shadow, true);
                use(_sunPass);
                for (size_t i = 0; i < p.cascades.size(); ++i)
                {
                    if (!useWind() && _csm.cached[i] == p.cascades[i])
                        continue;
                    EX_TRY(drawCascade(p, i, split ? Casters::Dynamic : Casters::All));
                    // A moving tile must also be redrawn once when wind stops.
                    _csm.cached[i] = useWind() ? vec4(0) : p.cascades[i];
                    if (measuring)
                        ++_csm.updates[i];
                }
                end();
                sample(_shadow);
                bindings = {};
            }
            return gpuCheckpoint(cmd);
        }

        Result<> prepareCity(const Params& p)
        {
            select(_city);
            if (!_lightingReady)
            {
                // Bake the far shadow, lamp atlas, rain shelter and probes in the rest pose.
                Params rest = p;
                rest.wind = vec4(0);
                EX_TRY(gpuCheckpoint(cmd)); // Initial uploads
                _csm.invalidate();
                begin({}, _shadow);
                shadowViewport({{0, 0}, {shadowSize, shadowSize}});
                use(_sunPass);
                _sunPass.params = rest;
                for (const auto& part : _groups)
                {
                    bindings.textures[0] = _materials[part.material].albedo;
                    EX_TRY(indexed(part.count, 1, part.first));
                }
                end();
                sample(_shadow);
                // Share the lamp binding with a separate shelter tile. Keep all existing
                // rows on a weather change and only grow on the first switch to a larger layout.
                const bool needShelter = useWeather() && !_hasShelter;
                const bool needLamps = useLocalShadows() &&
                                       _lampAtlas->extent.height < atlasExtent(night(), _hasShelter).height;
                if (needShelter || needLamps)
                {
                    _hasShelter |= needShelter;
                    EX_ASSIGN(_lampAtlas, texture(atlasExtent(true, _hasShelter), VK_FORMAT_D32_SFLOAT));
                    _profiler.memory.targets += _lampAtlas->allocationBytes();
                    _local.ready = false;
                }
                if ((useWeather() || useLocalShadows()) && !_local.ready)
                    EX_TRY(bakeLocalShadows(rest));
                EX_TRY(gpuCheckpoint(cmd)); // Shadow
                _shadowCenter.reset();
                EX_TRY(bakeSky(rest));
                EX_TRY(captureStreet(rest));
                EX_TRY(gpuCheckpoint(cmd)); // Static reflection probe
                _lightingReady = true;
            }
            if (useCSM())
                EX_TRY(updateCascades(p));

            return {};
        }

        Result<> renderCity(const Params& p, float focalPixels, Bistro::Visibility& visibility)
        {
            if (_submission != Submission::Direct)
                EX_TRY(drawIndirect(p, visibility));
            else
            {
                EX_TRY(prepareDepth(p, nullptr));
                EX_TRY(drawDirect(p, focalPixels, visibility));
            }
            if (!_compiledBuffers || _submission == Submission::Direct)
                end();
            const bool tasks = _submission == Submission::TaskShader;
            if (!_compiledBuffers && (tasks || (_submission == Submission::MeshShader && _triangleMode == 2)))
            {
                // Both pass counters follow the indirect header. Read only after this slot's fence.
                auto& slot = _indirectFrames[_frameIndex];
                barrier((tasks ? VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT : 0) |
                            VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT);
                copyMeshCounters(slot);
                barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            }
            return publishCity();
        }

        Result<> publishCity()
        {
            if (_autoLayouts)
                return {};
            Texture::Batch batch(cmd, batchBarriers);
            if (_compiledGraph && usesGBuffer())
            {
                const auto attachments = _targets->surfaceInputs(nullptr);
                for (auto id : _lightingPlan.sampleImports)
                    batch.add(attachments[id.image], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                return {};
            }
            if (needsSurfaceData())
                for (auto* target : _targets->gbuffer)
                    batch.add(target, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            if (!usesGBuffer())
                batch.add(lightingTarget(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            batch.add(_targets->depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            return {};
        }

        using GraphInputs = std::array<Texture*, 6>;
        enum class ScreenMaps { None, Environment, Ambient };

        // Only consecutive fullscreen passes may share this state. Publish the last
        // result before any other command, including a profiler checkpoint.
        struct ScreenChain
        {
            Texture* previous{};
        };

        void finishChain(ScreenChain& chain)
        {
            if (chain.previous)
                sample(std::exchange(chain.previous, nullptr));
        }

        template <class T>
        Result<> screenPass(Pass<T>& pass, const T& p, Texture* target,
                            std::array<Texture*, 6> inputs, ScreenMaps maps = ScreenMaps::None,
                            Buffer* exposure = nullptr, ScreenChain* chain = nullptr)
        {
            std::span<Texture* const> before;
            if (chain && chain->previous)
                before = {&chain->previous, 1};
            EX_TRY(recordScreenPass(pass, p, target, inputs, maps, exposure, before, pass.program.blend != Blend::Opaque));
            if (chain && batchBarriers)
                chain->previous = target;
            else
                sample(target);
            return {};
        }

        template <class T>
        Result<> recordScreenPass(Pass<T>& pass, const T& p, Texture* target, const std::array<Texture*, 6>& inputs,
                                  ScreenMaps maps, Buffer* exposure, std::span<Texture* const> before, bool load,
                                  bool prepared = false)
        {
            if (prepared)
                beginPrepared({target}, nullptr, load);
            else
                begin({target}, nullptr, load, nullptr, 0, false, before);
            bindings = {.instances = exposure};
            bindings.textures = inputs;
            if (maps == ScreenMaps::Environment)
                bindEnvironment();
            else if (maps == ScreenMaps::Ambient)
            {
                bindings.cube = useIBL() ? _irradiance : _probe;
                const auto& g = _targets->gbuffer;
                bindings.table = {g[0], g[1], g[2], useIBL() ? _brdfLut : g[0]};
            }
            select(_quad);
            use(pass);
            pass.params = p;
            EX_TRY(vertices(3));
            end();
            return {};
        }

        void releaseSample() override
        {
            printGraphMemoryProfile();
            _transients.clear();
            _scratchPool.clear();
            _commandPools.clear();
            _meshQueries.destroy(_device);
            _rays.reset();
        }

        Result<Texture*> shadowTarget(VkFormat format)
        {
            auto* target = &images.emplace_back();
            EX_TRY(target->init(_device, _deviceMemoryProperties, _renderExtent, format, 1, VK_SAMPLE_COUNT_1_BIT, 1,
                                imageBarriers, VK_IMAGE_USAGE_STORAGE_BIT));
            target->nearest = true;
            _profiler.memory.targets += target->allocationBytes();
            return target;
        }

        VkDeviceSize filterBytes() const
        {
            return _targets->filteredMask->allocationBytes() + _targets->shadowHistory[0]->allocationBytes() +
                   _targets->shadowHistory[1]->allocationBytes();
        }

        struct Reprojection
        {
            mat4 inverseVP, previousVP;
        };

        Result<> prepareShadowFilter()
        {
            for (auto& target : _targets->shadowHistory)
                if (!target)
                    EX_ASSIGN(target, shadowTarget(hdr));
            if (!_targets->filteredMask)
                EX_ASSIGN(_targets->filteredMask, shadowTarget(VK_FORMAT_R32_SFLOAT));

            return {};
        }

        Result<> recordTemporal(const Params& p, Texture* normal, Texture* depth, Texture* raw,
                                Texture* previous, Texture* current)
        {
            const auto grid = Bistro::lightingGrid(_renderExtent, Shading::Compute);
            const Reprojection frame{p.inverseVP, _shadowFrame ? _previousVP : mat4(0.f)};
            bindings = {.textures = {nullptr, normal, nullptr, depth, raw, previous},
                        .output = current, .sync = ComputeSync::ImageTransition};
            return run(Kernel<Reprojection>{"BistroShadowTemporal.comp", frame}, grid.width, grid.height);
        }

        Result<> recordSpatial(Texture* current, Texture* filtered)
        {
            const auto grid = Bistro::lightingGrid(_renderExtent, Shading::Compute);
            Inputs spatial{.textures = {nullptr, nullptr, nullptr, nullptr, current}, .output = filtered,
                           .sync = ComputeSync::ImageTransition};
            return dispatch("BistroShadowSpatial.comp", spatial, {}, grid.width, grid.height);
        }

        Texture* previousShadow() const
        {
            // On a cut the shader ignores history, but the descriptor must still be valid.
            return _shadowFrame ? _targets->shadowHistory[(_shadowFrame & 1) ^ 1] : _targets->sunMask;
        }

        Result<> denoiseShadows(const Params& p)
        {
            EX_TRY(prepareShadowFilter());
            auto* current = _targets->shadowHistory[_shadowFrame & 1];
            current->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            EX_TRY(recordTemporal(p, _targets->gbuffer[1], _targets->depth, _targets->sunMask, previousShadow(), current));
            sample(current);
            if (_profileShadows)
                EX_TRY(gpuCheckpoint(cmd));

            _targets->filteredMask->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            EX_TRY(recordSpatial(current, _targets->filteredMask));
            sample(_targets->filteredMask);
            _previousVP = p.vp;
            ++_shadowFrame;
            return {};
        }

        const char* rayKernel() const
        {
            if (_rays->alpha == Bistro::ShadowAlpha::Opaque)
                return "BistroRay_opaque.comp";
            const bool packed = _city.layout.strides[0] == 16;
            if (_rays->clusterCount)
                return packed ? "BistroRay_clas_vertices.comp" : "BistroRay_clas.comp";
            return packed ? "BistroRay_vertices.comp" : "BistroRay.comp";
        }

        Result<> prepareRayShadows(const Params& p)
        {
            const auto stride = _city.layout.strides[0];
            const bool packed = stride == 16;
            auto* vertices = _city.streams[0];
            if (!_rays)
            {
                auto createScene = [&]()
                {
                    _rays = std::make_unique<Bistro::RayScene>();
                    const Bistro::RayBuildOptions options{.preference = _buildPreference,
                                                          .alpha = _shadowAlpha,
                                                          .opacity = _omm,
                                                          .compactBlas = _compactBlas,
                                                          .clusters = _clas ? &_clusterGeometry : nullptr,
                                                          .packClusters = _packClas};
                    return _rays->init(_device, _physicalDevice, _deviceMemoryProperties, Renderer::bindings,
                                       repeatSampler, _groups, _materials, _rayLod.ranges,
                                       *vertices, *_city.indices, stride, _frameIndex, options, heaps.get());
                };
                auto initialized = createScene();
                if (!initialized && _clas && initialized.error().result != VK_ERROR_DEVICE_LOST)
                {
                    std::printf("Bistro CLAS initialization failed (%s), using triangle BLAS\n",
                                initialized.error().message.c_str());
                    _canClas = _clas = false;
                    initialized = createScene();
                }
                if (!initialized && _omm && initialized.error().result != VK_ERROR_DEVICE_LOST)
                {
                    std::printf("Bistro OMM initialization failed (%s), using shader alpha test\n",
                                initialized.error().message.c_str());
                    _canOmm = _omm = false;
                    initialized = createScene();
                }
                EX_TRY(initialized);
                _profiler.memory.lighting += _rays->residentBytes();
                if (_rays->opacity)
                {
                    EX_TRY(_rays->opacity->record(cmd, _groups, _materials, _rayLod.ranges,
                                                  vertices, _city.indices, packed,
                                                  [this](const char* name, const Inputs& in, const Push& push,
                                                         uint32_t x, uint32_t y)
                                                  { return dispatch(name, in, push, x, y); },
                                                  [this](auto... args) { barrier(args...); }));
                    EX_TRY(gpuCheckpoint(cmd));
                }
                if (auto* clusters = _rays->clusterBuild())
                {
                    bindings = {.vertices = vertices, .instances = &_rays->positions(),
                                .extra = &clusters->remap};
                    const auto* gather = packed ? "BistroRayPositions_clas_vertices.comp" :
                                                  "BistroRayPositions_clas.comp";
                    EX_TRY(run(Kernel<Params>{gather, p}, (clusters->vertexCount + 127) / 128));
                }
                else if (packed)
                {
                    bindings = {.vertices = vertices, .instances = &_rays->positions()};
                    EX_TRY(run(Kernel<Params>{"BistroRayPositions.comp", p},
                               uint32_t((vertices->size() / stride + 127) / 128)));
                }
                _rays->record(cmd, [this](auto... args) { barrier(args...); });
                EX_TRY(gpuCheckpoint(cmd));
            }
            else if (_clas ? _packClas : _compactBlas)
            {
                bool copied{};
                EX_ASSIGN(copied, _rays->compact(cmd, _physicalDevice, _deviceMemoryProperties, _frameIndex,
                                                [this](auto... args) { barrier(args...); }));
                if (copied)
                    EX_TRY(gpuCheckpoint(cmd));
            }
            if (!_compiledGraph && !_targets->sunMask)
                EX_ASSIGN(_targets->sunMask, shadowTarget(VK_FORMAT_R32_SFLOAT));
            return {};
        }

        Push raySampling(float phase) const
        {
            Push sampling{};
            if (softShadows())
            {
                // Additive R2 sequence with a separate per-pixel rotation in BistroRay.comp.
                sampling.params = vec4(std::tan(radians(_sunRadius)), fract(.7548776662466927 * _shadowFrame),
                                       fract(.5698402909980533 * _shadowFrame), phase);
            }
            return sampling;
        }

        Result<> recordTrace(const Params& p, const Push& sampling, Texture* normal, Texture* depth, Texture* target,
                             DynamicUniformSlice& constants, ComputeSync sync)
        {
            EX_ASSIGN(constants, writeUniforms(&p, sizeof(p)));
            Inputs inputs{.vertices = _clas ? nullptr : &_rays->offsets,
                          .instances = _city.streams[0], .extra = _city.indices,
                          .textures = {nullptr, normal, nullptr, depth}, .output = target, .constants = constants,
                          .sync = sync};
            const auto grid = Bistro::shadowGrid(_renderExtent, checkerboardShadows());
            return dispatch(rayKernel(), inputs, sampling, grid.width, grid.height, 1, &_rays->table);
        }

        Result<> recordFill(const Push& sampling, Texture* normal, Texture* depth, Texture* target,
                            DynamicUniformSlice constants, ComputeSync sync)
        {
            Inputs fill{.textures = {nullptr, normal, nullptr, depth}, .output = target,
                        .constants = constants, .sync = sync};
            const auto grid = Bistro::shadowGrid(_renderExtent, true);
            return dispatch("BistroShadowFill.comp", fill, sampling, grid.width, grid.height);
        }

        Result<> traceShadows(const Params& p, float phase)
        {
            EX_TRY(prepareRayShadows(p));
            const auto sampling = raySampling(phase);
            DynamicUniformSlice constants{};
            auto* target = _targets->sunMask;
            target->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            EX_TRY(recordTrace(p, sampling, _targets->gbuffer[1], _targets->depth, target, constants, ComputeSync::Global));
            if (checkerboardShadows())
            {
                EX_TRY(gpuCheckpoint(cmd));
                EX_TRY(recordFill(sampling, _targets->gbuffer[1], _targets->depth, target, constants, ComputeSync::Global));
            }
            sample(target);
            return {};
        }

        std::array<Texture*, 6> lightingInputs(Params& p, bool raw = false) const
        {
            // Only the direct sun term sees the visibility mask. Air and probe retain the light-space map.
            p.sun.w = _rayEnabled ? 1.f : 0.f;
            auto* mask = softShadows() && !raw ? _targets->filteredMask : _targets->sunMask;
            return _targets->surfaceInputs(_rayEnabled ? mask : _shadow);
        }

        Result<> lightGBuffer(Params p)
        {
            const auto inputs = lightingInputs(p);
            if (useContacts())
                p.sun.w = -1.f;
            auto* target = lightingTarget();
            if (_shading == Shading::Deferred)
                return screenPass(_lighting, p, target, inputs, ScreenMaps::Environment);

            target->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            EX_TRY(recordComputeLighting(p, target, inputs));
            sample(target);
            return {};
        }

        Result<> recordComputeLighting(const Params& p, Texture* target, const std::array<Texture*, 6>& inputs)
        {
            const auto grid = Bistro::lightingGrid(_renderExtent, _shading);
            const auto* shader = _shading == Shading::Compute16 ? "BistroLighting16.comp" : "BistroLighting.comp";
            bindings = {.textures = inputs, .output = target, .sync = ComputeSync::ImageTransition};
            bindEnvironment();
            return run(Kernel<Params>{shader, p}, grid.width, grid.height);
        }

        Params contactParams(Params p) const
        {
            const float phase = useTAA() ? float(_taaFrame % 8) * .125f : 0.f;
            p.settings = vec4(_contactLength, _contactStrength, phase,
                              _renderExtent.height / std::tan(.5f * radians(verticalFov)));
            p.material = vec4(cameraNear, cameraFar, 0, 0);
            return p;
        }

        template<class T>
        Result<> frameScreenPass(Pass<T>& pass, const T& p, Texture* target, const GraphInputs& inputs,
                                 ScreenMaps maps = ScreenMaps::None, Buffer* exposure = nullptr)
        {
            if (!_autoLayouts)
                return screenPass(pass, p, target, inputs, maps, exposure);
            return recordScreenPass(pass, p, target, inputs, maps, exposure, {},
                                    pass.program.blend != Blend::Opaque, true);
        }

        Result<> drawContactShadows(const Params& p)
        {
            return frameScreenPass(_contactPass, contactParams(p), _targets->hdr, _targets->surfaceInputs(_targets->sceneColor));
        }

        vec4 fogParameters(float phase) const
        {
            // The post pass reuses X to choose HDR output or automatic/manual tone mapping.
            return vec4(phase, float(useVolumetrics()), _fogFalloff, _anisotropy);
        }

        // Bind histories for the entire frame. Advance each pair only after its last current-frame use.
        Result<> prepareScreenImages()
        {
            const VkExtent2D size{std::max(1u, _renderExtent.width / 2), std::max(1u, _renderExtent.height / 2)};
            const auto history = [&](auto& pair) -> Result<>
            {
                if (!pair.front())
                    for (auto& target : pair)
                    {
                        EX_ASSIGN(target, texture(size));
                        _profiler.memory.targets += target->allocationBytes();
                    }
                return {};
            };
            if (useSSGI() && _gi.temporal)
                EX_TRY(history(_targets->giHistory));
            if (!useGTAO())
                return {};

            // Spatial AO is sampled during the atmosphere pass. Inspection extends its lifetime too.
            const bool preserve = !temporalGTAO() || inspectingImage("GTAO raw");
            if (!_planScratch && (!_targets->aoRaw || (_targets->sharedAO() && preserve)))
            {
                if (_targets->sharedAO())
                    std::puts("Bistro transient images separate | preserving GTAO raw | saved=0");
                EX_ASSIGN(_targets->aoRaw, texture(size));
                _profiler.memory.targets += _targets->aoRaw->allocationBytes();
            }
            if (temporalGTAO())
                EX_TRY(history(_targets->aoHistory));
            return {};
        }

        template<class T>
        Result<> effectPass(Pass<T>& pass, const T& p, Texture* target, const GraphInputs& inputs)
        {
            if (_expanded)
                return frameScreenPass(pass, p, target, inputs);
            return screenPass(pass, p, target, inputs);
        }

        Texture* previousGI() const
        {
            return _gi.temporal && _giFrame ? _targets->giHistory[(_giFrame & 1) ^ 1] : _targets->bloom.front();
        }

        Texture* filteredGI() const
        {
            return _gi.temporal ? _targets->giHistory[_giFrame & 1] : _targets->air;
        }

        Result<> traceGI(Params p)
        {
            markPass(cmd, "SSGI trace");
            p.settings = vec4(_gi.radius, .5f * _renderExtent.height / std::tan(.5f * radians(verticalFov)),
                              float(_giFrame % 8), _gi.radianceLimit);
            return effectPass(_giTrace, p, _targets->bloom.front(), _targets->surfaceInputs(_targets->hdr));
        }

        Result<> filterGI(const Params& p)
        {
            markPass(cmd, _gi.temporal ? "SSGI temporal" : "SSGI spatial");
            const Reprojection frame{p.inverseVP, _gi.temporal && _giFrame ? _previousGiVP : mat4(0.f)};
            return effectPass(_giFilter, frame, filteredGI(),
                              {nullptr, _targets->gbuffer[1], nullptr, _targets->depth, _targets->bloom.front(), previousGI()});
        }

        Result<> resolveGI(Params p, Texture* sceneColor)
        {
            markPass(cmd, "SSGI resolve");
            p.settings = vec4(1.f / cameraNear, 1.f / cameraFar, _gi.intensity, float(_gi.view));
            _giResolve.program.blend = _gi.view ? Blend::Opaque : Blend::Add;
            EX_TRY(effectPass(_giResolve, p, sceneColor, _targets->surfaceInputs(filteredGI())));
            if (_gi.temporal)
            {
                _previousGiVP = p.vp;
                ++_giFrame;
            }
            return {};
        }

        Result<> prepareCloudShadow(Params& p)
        {
            // Centre the map in the moving cloud frame. A quarter-tile shift is
            // an integral number of texels, keeping the overlap stable.
            const auto sun = vec3(p.sun);
            const auto right = normalize(cross(vec3(0, 1, 0), sun));
            const auto up = cross(sun, right);
            const auto origin = vec3(p.eye) - vec3(p.clouds.y, 0, p.clouds.z);
            constexpr float span = 2560.f;
            const auto center = round(vec2(dot(origin, right), dot(origin, up)) / (span / 4)) * (span / 4);
            p.shafts = vec4(_shaftStrength, center, span);
            if (_shadowCenter == center)
                return {};

            if (!_cloudShadow)
            {
                EX_ASSIGN(_cloudShadow, texture({cloudShadowSize, cloudShadowSize}, VK_FORMAT_R16_SFLOAT));
                _profiler.memory.targets += _cloudShadow->allocationBytes();
            }
            EX_TRY(screenPass(_shadowBake, p, _cloudShadow, {nullptr, _cloudNoise}));
            _shadowCenter = center;
            ++_cloudShadowBuilds;
            return {};
        }

        Texture* previousAO() const
        {
            return _aoFrame ? _targets->aoHistory[(_aoFrame & 1) ^ 1] : _targets->aoRaw;
        }

        Result<> traceAO(Params p)
        {
            markPass(cmd, "GTAO horizons");
            p.settings = vec4(_aoRadius, .5f * float(_renderExtent.height) / std::tan(.5f * radians(verticalFov)),
                              float(_aoFrame % 8), 0);
            return effectPass(_gtao, p, _targets->aoRaw, {nullptr, _targets->gbuffer[1], nullptr, _targets->depth});
        }

        Result<> filterAO(const Params& p)
        {
            markPass(cmd, "GTAO temporal");
            const Reprojection frame{p.inverseVP, _aoFrame ? _previousAOVP : mat4(0.f)};
            return effectPass(_gtaoTemporal, frame, _targets->aoHistory[_aoFrame & 1],
                              {nullptr, nullptr, nullptr, _targets->depth, _targets->aoRaw, previousAO()});
        }

        Result<> drawAtmosphere(Params p)
        {
            markPass(cmd, "Atmosphere");
            auto* visibility = temporalGTAO() ? _targets->aoHistory[_aoFrame & 1] :
                               useGTAO() ? _targets->aoRaw : _targets->depth;
            if (useGodRays() && useClouds())
                EX_TRY(prepareCloudShadow(p));
            p.settings.w = useGTAO() ? 1.f : 0.f;
            p.material = fogParameters(useTAA() ? float((_taaFrame * 3) % 8) * .125f : 0.f);
            EX_TRY(effectPass(_atmosphere, p, _targets->air,
                              {_targets->depth, _shadow, visibility, (useLocalShadows() || useWeather()) ? _lampAtlas : _shadow,
                               useGodRays() && useClouds() ? _cloudShadow : _shadow}));
            if (temporalGTAO())
            {
                _previousAOVP = p.vp;
                ++_aoFrame;
            }
            return {};
        }

        const char* ssrFilterName() const
        {
            if (!_neuralSSR)
                return "CLASSIC";
            return _config.vulkan.fp16VectorWidth ? "NV" : "SCALAR";
        }

        bool captureSSR() const
        {
            return useTemporalSSR() && _ssrCapture.scheduled(_run.submitted, _run.warmup, _run.samples);
        }

        Params reflectionParams(Params p)
        {
            // The reference, trace and reconstruction must see the same stochastic sequence index.
            const float phase = _stochasticSSR ? float(_ssrSequence++ & 0x00ffffffu) : 0.f;
            p.settings = vec4(_ssrDistance, cameraNear, useTemporalSSR() ? 1.f : 0.f, phase);
            return p;
        }

        Result<> traceReflections(const Params& p, bool reference)
        {
            auto* output = reference ? _targets->ssrReference : _targets->ssrColor;
            const bool managed = _autoLayouts && (!reference || _expanded);
            if (reference)
                EX_TRY(_ssrCapture.begin(_frameIndex, _run.submitted, unsigned(_lastShot), _stochasticSSR));
            if (!managed)
                output->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings = {.textures = _targets->surfaceInputs(_targets->hdr), .output = output,
                        .sync = ComputeSync::ImageTransition};
            bindEnvironment();
            bindings.cube = _targets->pyramid;
            const auto grid = Bistro::lightingGrid(_renderExtent, Shading::Compute);
            const char* trace = _stochasticSSR ? "BistroSSRStochastic.comp" : "BistroSSR.comp";
            const char* golden = _stochasticSSR ? "BistroSSRStochasticReference.comp" : "BistroSSRReference.comp";
            EX_TRY(run(Kernel<Params>{reference ? golden : trace, p}, grid.width, grid.height));
            if (!managed)
                sample(output);
            return {};
        }

        Texture* previousSSR() const
        {
            return _ssrFrame ? _targets->ssrHistory[(_ssrFrame & 1) ^ 1] : _targets->ssrColor;
        }

        Texture* previousReceiver() const
        {
            return _ssrFrame ? _targets->ssrReceiver : _targets->ssrColor;
        }

        Result<> temporalReflections(const Params& p)
        {
            markPass(cmd, "SSR temporal");
            auto* current = _targets->ssrHistory[_ssrFrame & 1];
            const Reprojection frame{p.inverseVP, _ssrFrame ? _previousSSRVP : mat4(0.f)};
            const auto grid = Bistro::lightingGrid(_renderExtent, Shading::Compute);
            if (!_expanded || !_autoLayouts)
                current->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings = {.textures = {_targets->gbuffer[0], _targets->gbuffer[1], previousReceiver(),
                                     _targets->depth, _targets->ssrColor, previousSSR()},
                        .output = current, .sync = ComputeSync::ImageTransition};
            const char* temporal = _stochasticSSR ? "BistroSSRStochasticTemporal.comp" : "BistroSSRTemporal.comp";
            EX_TRY(run(Kernel<Reprojection>{temporal, frame}, grid.width, grid.height));
            if (!_expanded || !_autoLayouts)
                sample(current);
            return {};
        }

        // Rotation happens only after reprojection and before resolving the spatial MRT layouts.
        void prepareSpatialSSR(bool keepTrace)
        {
            if (keepTrace)
                std::swap(_targets->ssrColor, _targets->ssrHistory[(_ssrFrame & 1) ^ 1]);
        }

        Result<> spatialReflections(const Params& p, bool capture)
        {
            auto* current = _targets->ssrHistory[_ssrFrame & 1];
            auto* raw = _neuralSSR || capture ? _targets->ssrHistory[(_ssrFrame & 1) ^ 1] : nullptr;
            const bool managed = _expanded && _autoLayouts;
            if (managed)
                beginPrepared({_targets->ssrColor, _targets->ssrReceiver}, nullptr, false);
            else
                begin({_targets->ssrColor, _targets->ssrReceiver});
            bindings = {.vertices = _neuralSSR ? _ssrWeights[_stochasticSSR ? 1 : 0] : nullptr,
                        .instances = capture ? _ssrCapture.records : nullptr,
                        .textures = {_targets->gbuffer[0], _targets->gbuffer[1], _targets->hdr,
                                     _targets->depth, current, capture ? _targets->ssrReference : nullptr},
                        .cube = raw};
            _ssrSpatial.program.fragment = capture ? std::format("BistroSSR_{}_capture.frag", ssrFilterName()) :
                _neuralSSR ? std::format("BistroSSR_{}.frag", ssrFilterName()) : "BistroSSRSpatial.frag";
            markPass(cmd, _neuralSSR ? "Neural spatial SSR" : "SSR spatial");
            select(_quad);
            use(_ssrSpatial);
            _ssrSpatial.params = p;
            EX_TRY(vertices(3));
            end();
            if (capture)
                barrier(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            if (!managed)
                sampleTogether({_targets->ssrColor, _targets->ssrReceiver});
            _previousSSRVP = p.vp;
            ++_ssrFrame;
            return {};
        }

        Result<> reflectScreen(const Params& p, std::span<GraphImageLayouts::Barrier> publish = {})
        {
            if (!_unified)
            {
                EX_TRY(buildPyramid(true));
                EX_TRY(gpuCheckpoint(cmd));
            }
            const auto reflection = reflectionParams(p);
            const bool capture = captureSSR();
            if (capture)
                EX_TRY(traceReflections(reflection, true));
            EX_TRY(traceReflections(reflection, false));
            if (_autoLayouts)
                EX_TRY(recordImageBarriers(publish, [this](size_t id) { return frameImage(id); }));
            EX_TRY(gpuCheckpoint(cmd));
            if (useTemporalSSR())
            {
                EX_TRY(temporalReflections(reflection));
                EX_TRY(gpuCheckpoint(cmd));
                prepareSpatialSSR(_neuralSSR || capture);
                EX_TRY(spatialReflections(reflection, capture));
                EX_TRY(gpuCheckpoint(cmd));
            }
            return {};
        }

        struct MotionFrame
        {
            mat4 reprojection;
            vec4 planes;
            mat4 inverseVP, previousVP;
            vec4 wind, previousWind;
            vec4 jitter;
        };

        struct MotionTest
        {
            vec4 current, previous, lens, jitter;
        };

        template<class T>
        Result<> cameraPass(Pass<T>& pass, const T& p, Texture* target, const GraphInputs& inputs,
                            Buffer* exposure = nullptr)
        {
            if (_cameraPasses)
                return frameScreenPass(pass, p, target, inputs, ScreenMaps::None, exposure);
            return screenPass(pass, p, target, inputs, ScreenMaps::None, exposure);
        }

        void beginCameraPair(Texture* a, Texture* b, bool load = false)
        {
            if (_cameraPasses && _autoLayouts)
                beginPrepared({a, b}, nullptr, load);
            else
                begin({a, b}, nullptr, load);
        }

        void endCameraPair(Texture* a, Texture* b)
        {
            end();
            if (!_cameraPasses || !_autoLayouts)
                sampleTogether({a, b});
        }

        Result<> drawMotionTest(Texture* velocity)
        {
            // A rigid object moving independently of the camera. Use a fixed step so
            // captures are repeatable even when GPU timings differ between runs.
            const auto sphere = [](uint32_t frame)
            {
                const float a = float(frame % 180) * (two_pi<float>() / 180.f);
                return vec4(1.25f * std::sin(a), .15f * std::sin(2 * a), 2.4f + .3f * std::cos(a), .26f);
            };
            const float focal = .5f * _renderExtent.height / std::tan(.5f * radians(verticalFov));
            markPass(cmd, "Motion test");
            beginCameraPair(_targets->sceneColor, velocity, true);
            bindings = {.textures = {_targets->depth}};
            select(_quad);
            use(_motionTestPass);
            _motionTestPass.params = {sphere(_motionFrame), sphere(_motionFrame ? _motionFrame - 1 : 0),
                                      vec4(focal, cameraNear, cameraFar, float(_motionFrame != 0)),
                                      vec4(_jitterUV, 0, 0)};
            EX_TRY(vertices(3));
            endCameraPair(_targets->sceneColor, velocity);
            ++_motionFrame;
            return {};
        }

        Result<> motionVectors(Texture* velocity, const Params& p)
        {
            // Convert (ndc.xy, 1, reciprocal view depth) to stable clip coordinates.
            // Zero reciprocal depth gives a direction, removing camera translation for sky.
            // Compose in double precision before narrowing to avoid cancellation at distance.
            const double n = cameraNear, f = cameraFar;
            dmat4 clip(1.0);
            clip[2] = dvec4(0, 0, (f + n) / (f - n), 1);
            clip[3] = dvec4(0, 0, -2.0 * n * f / (f - n), 0);
            const bool stationary = _stableVP == _previousMotionVP;
            // A stationary camera still projects moving foliage. Keep clip.w = 1 for
            // points expressed relative to their current view depth.
            MotionFrame frame{mat4(clip), vec4(cameraNear, cameraFar, float(_motionFrame != 0), float(stationary)),
                              p.inverseVP, _previousMotionVP, p.wind, _previousWind,
                              vec4(_stability ? _jitterUV : vec2(0), 0, 0)};
            if (_motionFrame && !stationary)
                frame.reprojection = mat4(dmat4(_previousMotionVP) * inverse(dmat4(_stableVP)) * clip);
            EX_TRY(cameraPass(_motion, frame, velocity, {_targets->depth, useWind() ? _targets->gbuffer[2] : _targets->depth}));
            _previousWind = p.wind;
            _previousMotionVP = _stableVP;
            if (!_motionTest)
                ++_motionFrame;
            return {};
        }

        struct TemporalFrame
        {
            vec4 jitter;
            vec4 history; // Valid frame count, stability enabled, reserved.
        };

        // Native post effects borrow the consumed scene targets. With TSR these are
        // smaller than the display, so allocate matching scratch only for active effects.
        Result<> displayTarget(Texture*& target, unsigned divisor = 1)
        {
            if (!target)
            {
                const VkExtent2D size{std::max(1u, extent.width / divisor), std::max(1u, extent.height / divisor)};
                EX_ASSIGN(target, texture(size));
                _profiler.memory.targets += target->allocationBytes();
            }
            return {};
        }

        Texture* displayMotion() const
        {
            return useTSR() ? _displayMotion : _targets->hdr;
        }

        bool exportDisplayMotion() const
        {
            return useTSR() && (useDepthOfField() || useMotionBlur() || _motionView);
        }

        // Keep the stage 36 reference path. Separate mode uses the same candidates
        // as the multi-image plan, each with a private allocation.
        bool planCameraScratch() const { return _multiScratch || (_planScratch && !_shareScratch); }

        Texture* cameraScratch() const
        {
            return useTSR() || (planCameraScratch() && !useSSR()) ? _displayScratch : _targets->ssrColor;
        }

        // Bind all camera attachments before the graph emits its first transition.
        Result<> prepareCameraImages()
        {
            if (useTAA())
                for (auto& target : _taaHistory)
                    EX_TRY(displayTarget(target));
            if (exportDisplayMotion())
                EX_TRY(displayTarget(_displayMotion));
            if (!planCameraScratch() && useTSR() && useMotionBlur() && useDepthOfField())
                EX_TRY(displayTarget(_displayScratch));
            if (_planScratch)
                return {};
            if (useDepthOfField())
            {
                if (useTSR())
                {
                    EX_TRY(displayTarget(_displayPacked, 2));
                    EX_TRY(displayTarget(_displayFar, 2));
                }
                EX_TRY(displayTarget(_nearField, 2));
            }
            if (useTSR() && useMotionBlur())
            {
                EX_TRY(displayTarget(_displayTiles, 8));
                EX_TRY(displayTarget(_displayNeighbors, 4));
            }
            return {};
        }

        Texture* previousTAA() const
        {
            return _taaFrame ? _taaHistory[(_taaFrame & 1) ^ 1] : _targets->sceneColor;
        }

        Result<> resolveTAA()
        {
            // History advances once per submission, independent of the swapchain image.
            auto* previous = previousTAA();
            result = _taaHistory[_taaFrame & 1];
            const TemporalFrame frame{vec4(_jitterUV, extent.width, extent.height),
                                      vec4(float(_taaFrame), float(_stability), 0, 0)};
            if (exportDisplayMotion())
            {
                // Export the same unjittered surface sample for full-resolution lens effects.
                beginCameraPair(result, _displayMotion);
                bindings = {.textures = {_targets->sceneColor, _targets->hdr, previous}};
                select(_quad);
                use(_tsrMotion);
                _tsrMotion.params = frame;
                EX_TRY(vertices(3));
                endCameraPair(result, _displayMotion);
            }
            else
            {
                EX_TRY(cameraPass(useTSR() ? _tsrResolve : _taaResolve, frame, result,
                                  {_targets->sceneColor, _targets->hdr, previous}));
            }
            if (_motionView)
                result = displayMotion();
            ++_taaFrame;
            return {};
        }

        struct ExposureSlot
        {
            Buffer* buffer{};
            std::span<vec4> result;
            uint32_t frame{};
            bool pending{};
        };

        static constexpr auto meterWidth = FrameGraph::meterWidth, meterHeight = FrameGraph::meterHeight;

        Result<Buffer*> meterBuffer(VkDeviceSize bytes)
        {
            auto& buffer = buffers.emplace_back();
            EX_TRY(buffer.init(_device, _deviceMemoryProperties, bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                               VK_BUFFER_USAGE_TRANSFER_SRC_BIT | addressUsage(), nullptr, BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(_device, buffer.handle(), &requirements);
            _profiler.memory.lighting += requirements.size;
            return &buffer;
        }

        Result<> prepareExposure()
        {
            auto account = [&](Buffer& buffer)
            {
                VkMemoryRequirements requirements{};
                vkGetBufferMemoryRequirements(_device, buffer.handle(), &requirements);
                _profiler.memory.lighting += requirements.size;
            };
            // Both display shaders declare binding 2, including manual and diagnostic modes.
            _exposureSlots.resize(frameCount());
            const vec4 initial(1, 0, 0, 0);
            for (auto& slot : _exposureSlots)
            {
                EX_ASSIGN(slot.buffer, storage(sizeof(vec4), &initial));
                EX_ASSIGN(slot.result, slot.buffer->mapped<vec4>());
                account(*slot.buffer);
            }
            if (!_maxLightGroup)
            {
                std::puts("Bistro auto exposure unavailable on graphics queue, using manual exposure");
                return {};
            }
            // Adaptation outlives the frame slot. The tile counts are fully overwritten each frame.
            EX_ASSIGN(_exposureHistory, meterBuffer(sizeof(float)));
            return {};
        }

        Result<> bindHistogram(bool pooled)
        {
            _histogram = nullptr;
            if (!useAutoExposure())
                return {};
            if (pooled)
                _histogram = _commandPools[_frameIndex].find(FrameGraph::Histogram);
            else
            {
                if (!_fallbackHistogram)
                    EX_ASSIGN(_fallbackHistogram, meterBuffer(FrameGraph::histogramBytes));
                _histogram = _fallbackHistogram;
            }
            return {};
        }

        Result<> buildHistogram(Texture* hdrColor)
        {
            return dispatch("BistroHistogram.comp", {.vertices = _histogram, .textures = {hdrColor},
                            .storageAccess = {PassInspector::Access::Target},
                            .sync = _unified ? ComputeSync::BufferGraph : ComputeSync::Global},
                            {}, meterWidth, meterHeight);
        }

        Result<> meterExposure()
        {
            auto& slot = _exposureSlots[_frameIndex];
            // Tours advance by camera samples, independently of GPU speed. Keep adapting across cuts.
            Push settings;
            settings.params = vec4(_run.finished ? _previewDelta : 1.f / 60.f,
                                   exposureCompensation(), _darkRate, _brightRate);
            settings.mode = ivec4(meterWidth * meterHeight, int(_meterValid), 0, 0);
            using Access = PassInspector::Access;
            EX_TRY(dispatch("BistroExposure.comp", {.vertices = _histogram, .instances = slot.buffer,
                            .extra = _exposureHistory, .storageAccess = {Access::Input, Access::Target, Access::ReadWrite},
                            .sync = _unified ? ComputeSync::BufferGraph : ComputeSync::Global}, settings, 1));
            if (!_unified)
                barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            _meterValid = true;
            slot.frame = _run.submitted;
            slot.pending = true;
            return {};
        }

        // Resolve logical slots every frame. A cached plan owns neither DRS targets nor history handles.
        template<class Plan, class Images, class Label, class Record>
        Result<> recordGraph(const Plan& plan, const Images& slots, size_t only, Label label, Record record)
        {
            std::span steps{plan.steps};
            if (only != SIZE_MAX)
                steps = steps.subspan(only, 1);
            for (const auto& step : steps)
            {
                // Lighting and Bloom use whole views. Mip and face schedules have
                // separate recorders that select individual Vulkan image views.
                if (step.pass.output.image >= slots.size() || step.sampleBefore.size() > GraphInputs{}.size())
                    return fail(ErrorKind::InvalidState, "Invalid fullscreen graph step");
                label(step.pass.op);
                auto* target = slots[step.pass.output.image];
                GraphInputs inputs{}, before{};
                for (size_t i = 0; i < step.pass.inputs.size(); ++i)
                    inputs[i] = slots[step.pass.inputs[i].image];
                if (_autoLayouts)
                {
                    EX_TRY(record(step, target, inputs, std::span<Texture* const>{}));
                    if (step.pass.checkpoint)
                        EX_TRY(gpuCheckpoint(cmd));
                    continue;
                }
                for (size_t i = 0; i < step.sampleBefore.size(); ++i)
                    before[i] = slots[step.sampleBefore[i].image];
                const std::span<Texture* const> reads{before.data(), step.sampleBefore.size()};
                // Graphics begin() batches these reads with the color attachment transition.
                if (step.compute())
                {
                    Texture::Batch batch(cmd, batchBarriers);
                    for (auto* image : reads)
                        batch.add(image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    batch.add(target, step.outputLayout());
                }
                EX_TRY(record(step, target, inputs, reads));
                if (!step.sampleAfter.empty())
                {
                    Texture::Batch batch(cmd, batchBarriers);
                    for (auto id : step.sampleAfter)
                        batch.add(slots[id.image], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                }
                if (step.pass.checkpoint)
                    EX_TRY(gpuCheckpoint(cmd));
            }
            return {};
        }

        Result<> prepareLightingGraph()
        {
            const LightingGraph::Key key{_shading, passMode(), useContacts(), _profileShadows,
                                         _rayEnabled ? _renderExtent.width : 0u, _rayEnabled ? _renderExtent.height : 0u};
            if (_lightingKey == key)
                return {};
            if (_compiledGraph)
            {
                EX_ASSIGN(_lightingPlan, LightingGraph::compile(key));
                const auto compute = std::ranges::count_if(_lightingPlan.steps, [](const auto& s) { return s.compute(); });
                std::printf("Bistro Lighting graph compiled | %s | passes=%zu compute=%zu edges=%zu barriers=%zu\n",
                            Bistro::shadingName(_shading), _lightingPlan.steps.size(), size_t(compute),
                            _lightingPlan.edges, _lightingPlan.transitions);
            }
            else
                std::printf("Bistro Lighting graph manual | %s\n", Bistro::shadingName(_shading));
            _lightingKey = key;
            return {};
        }

        void lightingGraphPanel() const
        {
            if (!usesGBuffer())
                return;
            if (!_compiledGraph)
            {
                ImGui::TextDisabled("Lighting graph   |   Manual");
                return;
            }
            if (!ImGui::TreeNode("Lighting graph", "Lighting graph   |   %zu passes   %zu edges   %zu barriers",
                                 _lightingPlan.steps.size(), _lightingPlan.edges, _lightingPlan.transitions))
                return;
            ImGui::TextDisabled("%zu attachment imports   /   * GPU checkpoint", _lightingPlan.sampleImports.size());
            for (const auto& step : _lightingPlan.steps)
                ImGui::Text("%-8s %-19s %-13s %s", step.compute() ? "Compute" : "Graphics",
                            LightingGraph::name(step.pass.op), step.updateStorage() ? "GENERAL R/W" :
                            step.compute() ? "GENERAL" : "Color", step.pass.checkpoint ? "*" : "");
            ImGui::TreePop();
        }

        bool rawShadowView() const
        {
            return _inspect == 9 || _inspect == 10;
        }

        Result<> bindLightingTransients()
        {
            using G = LightingGraph;
            // Composite and the resource inspector are outside the lighting plan.
            const bool preserve = inspectingImage("Sun mask") || rawShadowView();
            std::array<Texture*, G::Count> bindings{};
            bindings[G::Raw] = _targets->sunMask;
            bindings[G::Filtered] = _targets->filteredMask;
            auto& usage = _targets->lightingUsage;
            const size_t previous = usage.images;
            EX_ASSIGN(usage, _transients.realize(_physicalDevice, _device, _deviceMemoryProperties, imageBarriers,
                                                 _unified ? _framePlan.transients : _lightingPlan.transients,
                                                 bindings, _graphAliasing && !preserve));
            _targets->sunMask = bindings[G::Raw];
            _targets->filteredMask = bindings[G::Filtered];
            _profiler.memory.targets += usage.added;
            if (usage.added || previous != usage.images)
            {
                for (auto id : {G::Raw, G::Filtered})
                    if (auto* image = bindings[id])
                    {
                        image->nearest = true;
                        _debug.name(VK_OBJECT_TYPE_IMAGE, image->handle(),
                                    id == G::Raw ? "Bistro sun mask" : "Bistro filtered shadow");
                    }
                std::printf("Bistro graph pool | images=%zu allocations=%zu saved=%llu pinned=%d | %ux%u\n",
                            usage.images, usage.allocations, usage.saved, int(preserve),
                            _renderExtent.width, _renderExtent.height);
            }
            return {};
        }

        Result<> prepareLightingImages(const Params& p)
        {
            if (_rayEnabled)
            {
                markPass(cmd, "Ray shadows");
                EX_TRY(prepareRayShadows(p));
                EX_TRY(bindLightingTransients());
                if (softShadows())
                    EX_TRY(prepareShadowFilter());
            }
            return {};
        }

        std::array<Texture*, LightingGraph::Count> lightingSlots() const
        {
            const auto& gb = _targets->gbuffer;
            return {gb[0], gb[1], gb[2], _targets->depth, _shadow, previousShadow(), _targets->sunMask,
                    _targets->shadowHistory[_shadowFrame & 1], _targets->filteredMask, _targets->sceneColor, _targets->hdr};
        }

        Result<> drawLightingGraph(const Params& p, float phase, DynamicUniformSlice& constants, size_t only)
        {
            using G = LightingGraph;
            using Op = G::Op;
            if (!_autoLayouts && (only == SIZE_MAX || !only))
                EX_TRY(prepareLightingImages(p));
            const auto slots = lightingSlots();
            const auto sampling = raySampling(phase);
            const auto label = [&](Op op)
            {
                if (op == Op::Temporal)
                    markPass(cmd, "Shadow denoising");
                if (op == Op::Light || op == Op::Contacts)
                    markPass(cmd, G::name(op));
            };
            return recordGraph(_lightingPlan, slots, only, label,
                [&](const G::Compiler::Step& step, Texture* target, const GraphInputs& in,
                    std::span<Texture* const> before) -> Result<>
            {
                constexpr auto sync = ComputeSync::ImageTransition;
                switch (step.pass.op)
                {
                    case Op::Trace:
                        return recordTrace(p, sampling, in[0], in[1], target, constants, sync);
                    case Op::Fill:
                        return recordFill(sampling, in[0], in[1], target, constants, sync);
                    case Op::Temporal:
                        return recordTemporal(p, in[0], in[1], in[2], in[3], target);
                    case Op::Spatial:
                        EX_TRY(recordSpatial(in[0], target));
                        _previousVP = p.vp;
                        ++_shadowFrame;
                        return {};
                    case Op::Light:
                    {
                        Params light = p;
                        light.sun.w = _rayEnabled ? 1.f : useContacts() ? -1.f : 0.f;
                        if (step.compute())
                            return recordComputeLighting(light, target, in);
                        return recordScreenPass(_lighting, light, target, in, ScreenMaps::Environment,
                                                nullptr, before, step.load(), _autoLayouts);
                    }
                    case Op::Contacts:
                        return recordScreenPass(_contactPass, contactParams(p), target, in, ScreenMaps::None,
                                                nullptr, before, step.load(), _autoLayouts);
                }
                return fail(ErrorKind::InvalidState, "Unknown lighting pass");
            });
        }

        Result<> drawLightingManual(const Params& p, float phase)
        {
            if (usesGBuffer())
            {
                if (_rayEnabled)
                {
                    markPass(cmd, "Ray shadows");
                    EX_TRY(traceShadows(p, phase));
                    EX_TRY(gpuCheckpoint(cmd));
                    if (softShadows())
                    {
                        markPass(cmd, "Shadow denoising");
                        EX_TRY(denoiseShadows(p));
                        EX_TRY(gpuCheckpoint(cmd));
                    }
                }
                markPass(cmd, "Deferred lighting");
                EX_TRY(lightGBuffer(p));
                EX_TRY(gpuCheckpoint(cmd));
            }
            if (useContacts())
            {
                markPass(cmd, "Contact shadows");
                EX_TRY(drawContactShadows(p));
                EX_TRY(gpuCheckpoint(cmd));
            }
            return {};
        }

        void bloomGraphPanel() const
        {
            if (!_compiledGraph)
            {
                ImGui::TextDisabled("Bloom graph   |   Manual");
                return;
            }
            const auto& plan = _bloomPlans[size_t(activeBloom())];
            if (!ImGui::TreeNode("Bloom graph", "Bloom graph   |   %zu passes   %zu edges   %zu culled",
                                 plan.steps.size(), plan.edges, plan.culled))
                return;
            ImGui::TextDisabled("%zu image transitions   /   B0-B5 = bloom levels", plan.transitions);
            for (size_t i = 0; i < plan.steps.size(); ++i)
            {
                const auto& step = plan.steps[i];
                const auto image = [](size_t id)
                {
                    if (id == BloomGraph::source) return std::string("Scene");
                    if (id == BloomGraph::lens) return std::string("Lens");
                    return std::format("B{}", id);
                };
                std::string inputs;
                for (auto input : step.pass.inputs)
                    inputs += (inputs.empty() ? "" : ", ") + image(input.image);
                ImGui::Text("%2zu  %-10s  %s  ->  %s  %s", i + 1, BloomGraph::name(step.pass.op),
                            inputs.c_str(), image(step.pass.output.image).c_str(), step.load() ? "LOAD" : "CLEAR");
                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    const auto& span = plan.intervals[step.pass.output.image];
                    ImGui::Text("Target lifetime: %zu - %zu%s", span.first + 1, span.last + 1,
                                span.exported ? "   /   Export" : "");
                    for (auto dep : step.predecessors)
                        ImGui::Text("Depends on #%zu", dep + 1);
                    for (auto id : step.sampleBefore)
                        ImGui::Text("Sample before: %s", image(id.image).c_str());
                    for (auto id : step.sampleAfter)
                        ImGui::Text("Sample after: %s", image(id.image).c_str());
                    ImGui::EndTooltip();
                }
            }
            ImGui::TreePop();
        }

        Result<> drawBloom(Texture* sceneColor, const Params& p, size_t only)
        {
            const auto mode = activeBloom();
            const auto& plan = _bloomPlans[size_t(mode)];
            if (_loggedBloom != mode)
            {
                _loggedBloom = mode;
                if (_compiledGraph)
                    std::printf("Bistro Bloom graph compiled | %s | passes=%zu edges=%zu culled=%zu transitions=%zu\n",
                                bloomModes[size_t(mode)], plan.steps.size(), plan.edges, plan.culled, plan.transitions);
                else
                    std::printf("Bistro Bloom graph manual | %s\n", bloomModes[size_t(mode)]);
            }
            if (!_compiledGraph)
                return drawBloomManual(sceneColor, p);

            // A cached plan owns no VkImage or descriptor. Bind the current DRS level and
            // the selected lighting/SSR output each frame. Exposure is a read-only external buffer.
            std::array<Texture*, BloomGraph::imageCount> imagesById{};
            std::ranges::copy(_targets->bloom, imagesById.begin());
            imagesById[BloomGraph::source] = sceneColor;
            imagesById[BloomGraph::lens] = _targets->lens;
            const float exposure = useAutoExposure() ? 0.f : _exposure;
            auto* meter = _exposureSlots[_frameIndex].buffer;
            return recordGraph(plan, imagesById, only, [](BloomGraph::Op) {},
                [&](const BloomGraph::Compiler::Step& step, Texture* target, const GraphInputs& inputs,
                    std::span<Texture* const> before) -> Result<>
            {
                const auto& pass = step.pass;
                const auto record = [&](auto& shader, const auto& params, Buffer* buffer = nullptr)
                {
                    return recordScreenPass(shader, params, target, inputs, ScreenMaps::None, buffer,
                                            before, step.load(), _autoLayouts);
                };
                using Op = BloomGraph::Op;
                switch (pass.op)
                {
                    case Op::Classic:
                    {
                        auto down = p;
                        down.settings.w = inputs[0] == sceneColor ? 1.f : 0.f;
                        EX_TRY(record(_down, down));
                        break;
                    }
                    case Op::Down:
                        EX_TRY(record(_bloomDown, vec4(_bloomThreshold, _bloomKnee, exposure,
                                                       float(inputs[0] == sceneColor)), meter));
                        break;
                    case Op::Up:
                        EX_TRY(record(_bloomUp, vec4(_bloomRadius, .78f, 0, 0)));
                        break;
                    case Op::Lens:
                        EX_TRY(record(_lensPass, vec4(_streaks, _ghosts, exposure, float(width()) / height()), meter));
                        break;
                }
                return {};
            });
        }

        Result<> drawBloomManual(Texture* sceneColor, const Params& p)
        {
            const auto mode = activeBloom();
            auto* source = sceneColor;
            ScreenChain chain;
            if (mode == Bloom::Classic)
            {
                for (size_t i = 0; i < classicLevels; ++i)
                {
                    auto down = p;
                    down.settings.w = i == 0 ? 1.f : 0.f;
                    EX_TRY(screenPass(_down, down, _targets->bloom[i], {source}, ScreenMaps::None, nullptr, &chain));
                    source = _targets->bloom[i];
                }
                finishChain(chain);
                return gpuCheckpoint(cmd);
            }

            auto* meter = _exposureSlots[_frameIndex].buffer;
            const float exposure = useAutoExposure() ? 0.f : _exposure;
            for (auto* level : _targets->bloom)
            {
                const vec4 filter(_bloomThreshold, _bloomKnee, exposure, float(source == sceneColor));
                EX_TRY(screenPass(_bloomDown, filter, level, {source}, ScreenMaps::None, meter, &chain));
                source = level;
            }

            // Preserve the half-size highlights for the lens. Post combines them with the quarter-size glow.
            const vec4 tent(_bloomRadius, .78f, 0, 0);
            for (size_t i = _targets->bloom.size() - 1; i > 1; --i)
                EX_TRY(screenPass(_bloomUp, tent, _targets->bloom[i - 1], {_targets->bloom[i]},
                                  ScreenMaps::None, nullptr, &chain));
            finishChain(chain);
            EX_TRY(gpuCheckpoint(cmd));
            if (mode == Bloom::Lens)
            {
                const vec4 lens(_streaks, _ghosts, exposure, float(width()) / height());
                EX_TRY(screenPass(_lensPass, lens, _targets->lens, {_targets->bloom[0], _targets->bloom[1], _targets->bloom[3]},
                                  ScreenMaps::None, meter));
                EX_TRY(gpuCheckpoint(cmd));
            }
            return {};
        }

        Result<> prepareGrading()
        {
            constexpr auto size = Bistro::ColorGrading::size;
            VkImageFormatProperties image{};
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(_physicalDevice, hdr, &format);
            if (!_maxLightGroup || !(format.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
                vkGetPhysicalDeviceImageFormatProperties(_physicalDevice, hdr, VK_IMAGE_TYPE_3D,
                                                         VK_IMAGE_TILING_OPTIMAL, Texture::volumeUsage, 0,
                                                         &image) != VK_SUCCESS ||
                image.maxExtent.width < size || image.maxExtent.height < size || image.maxExtent.depth < size)
            {
                std::puts("Bistro grading unavailable, using ungraded presentation");
                return {};
            }

            _gradeLut = &images.emplace_back();
            EX_TRY(_gradeLut->initVolume(_device, _deviceMemoryProperties, {size, size, size},
                                         hdr, imageBarriers));
            _profiler.memory.lighting += _gradeLut->allocationBytes();
            return {};
        }

        Result<> bakeGrading()
        {
            const auto& look = _grade.look;
            Push values;
            values.color = vec4(look.temperature, look.tint, look.contrast, look.saturation);
            values.params = vec4(look.split, look.lift, 0, 0);
            constexpr auto groups = (Bistro::ColorGrading::size + 3) / 4;
            _gradeLut->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            EX_TRY(dispatch("BistroGrade.comp", {.output = _gradeLut, .sync = ComputeSync::ImageTransition},
                            values, groups, groups, groups));
            sample(_gradeLut);
            ++_grade.builds;
            _grade.dirty = false;
            return {};
        }

        struct ShutterFrame
        {
            vec4 shutter; // Half exposure in frames, preview scale, max radius, sample pairs.
            vec4 display; // HDR output, manual exposure, auto exposure, reserved.
        };

        ShutterFrame shutterFrame() const
        {
            // The benchmark advances in fixed steps. In preview keep a 60 Hz reference exposure.
            const float scale = _run.finished ? 1.f / std::max(60.f * _previewDelta, .125f) : 1.f;
            return ShutterFrame{
                vec4(_blur.angle / 720.f, scale, _blur.radius, float(_blur.pairs)),
                vec4(float(useTAA()), _exposure, float(useAutoExposure()), 0)};
        }

        Texture* motionTiles() const { return useTSR() ? _displayTiles : _targets->bloom[2]; }
        Texture* motionNeighbors() const { return useTSR() ? _displayNeighbors : _targets->bloom[1]; }

        Result<> drawMotionTiles()
        {
            markPass(cmd, "Motion tiles");
            return cameraPass(_motionTiles, shutterFrame(), motionTiles(), {displayMotion()});
        }

        Result<> drawMotionNeighbors()
        {
            markPass(cmd, "Motion neighbors");
            return cameraPass(_motionNeighbors, shutterFrame(), motionNeighbors(), {motionTiles()});
        }

        Result<> motionBlur()
        {
            markPass(cmd, "Motion blur");
            // SSR has separate history. Its resolved color is dead after HDR composition.
            auto* target = result != color ? color : cameraScratch();
            EX_TRY(cameraPass(_motionBlur, shutterFrame(), target, {result, displayMotion(), motionNeighbors()},
                              _exposureSlots[_frameIndex].buffer));
            result = target;
            return {};
        }

        struct FocusFrame
        {
            vec4 lens;   // Inverse focus, pupil radius in pixels, blur cap, highlight boost.
            vec4 planes; // Inverse near/far, TAA velocity source, hexagonal aperture.
            vec4 output; // Manual exposure, auto exposure, CoC diagnostic, reserved.
        };

        Texture* packedFocus() const { return useTSR() ? _displayPacked : _targets->bloom.front(); }
        Texture* farField() const { return useTSR() ? _displayFar : _targets->air; }
        Texture* focusDepth() const { return useMotionVectors() ? displayMotion() : _targets->depth; }

        FocusFrame focusFrame() const
        {
            const float focal = .5f * height() / std::tan(.5f * radians(verticalFov));
            return FocusFrame{
                vec4(1.f / _focus, .0005f * _dof.pupil * focal, _dof.radius * height() / 1080.f, _dof.highlights),
                vec4(1.f / cameraNear, 1.f / cameraFar, float(useMotionVectors()), float(_dof.hexagonal)),
                vec4(_exposure, float(useAutoExposure()), float(_dof.visualize), 0)};
        }

        Result<> prefilterFocus()
        {
            markPass(cmd, "DOF prefilter");
            return cameraPass(_dofPrefilter, focusFrame(), packedFocus(), {result, focusDepth()});
        }

        Result<> drawBokeh()
        {
            markPass(cmd, "Bokeh");
            beginCameraPair(farField(), _nearField);
            bindings = {.textures = {packedFocus()}};
            select(_quad);
            use(_bokeh);
            _bokeh.params = focusFrame();
            EX_TRY(vertices(3));
            endCameraPair(farField(), _nearField);
            return {};
        }

        Result<> depthOfField()
        {
            markPass(cmd, "DOF resolve");
            // Motion.z covers the test sphere too. Preserve velocity and linear HDR for motion blur.
            auto* target = useTAA() ? color : useMotionBlur() ? cameraScratch() : _targets->hdr;
            EX_TRY(cameraPass(_dofResolve, focusFrame(), target, {result, focusDepth(), farField(), _nearField},
                              _exposureSlots[_frameIndex].buffer));
            result = target;
            return {};
        }

        Result<> present() override
        {
            Push display{};
            if (useTAA())
                display.params = vec4(_exposure, _taaSharpen, float(_motionView), float(useAutoExposure()));
            if (showShadowView() || showBounce() || (useDepthOfField() && _dof.visualize))
                display.params = vec4(0, 0, -1, 0);
            const bool graded = useGrading();
            display.color.w = _grade.strength;
            Inputs inputs{.instances = _exposureSlots[_frameIndex].buffer,
                          .textures = {result, nullptr, graded ? _gradeLut : nullptr}};
            EX_TRY(fullscreen(graded ? "BistroGradedAA.frag" : "BistroAA.frag", inputs, display));
            // Include the final presentation bind, exclude warmup and preview frames.
            if (heaps && _pending[_frameIndex] && _run.submitted > _run.warmup)
                _heapStats.add(heaps->stats);
            return {};
        }

        Result<> drawRainStreaks(Params p, Texture* sceneColor)
        {
            // Hardware depth testing hides drops behind geometry. Meter the scene
            // before the streaks, but let bright drops participate in bloom and TAA.
            beginFramePass({sceneColor}, _targets->depth, true);
            bindings = {.textures = {_lampAtlas}};
            select(_quad);
            use(_rain);
            p.settings = vec4(float(_renderExtent.width), float(_renderExtent.height), 0, 0);
            _rain.params = p;
            EX_TRY(vertices(6, Bistro::Weather::drops));
            end();
            if (!_autoLayouts)
                sampleTogether({sceneColor, _targets->depth});
            return {};
        }

        Result<> compositeFrame(const Params& p, float phase, Texture* sceneColor)
        {
            markPass(cmd, "Composite");
            if (usesGBuffer() && _run.finished && _inspect)
            {
                auto view = p;
                view.settings.w = float(_inspect);
                view.material.w = phase;
                const auto inputs = lightingInputs(view, rawShadowView());
                EX_TRY(frameScreenPass(_inspector, view, _targets->sceneColor, inputs));
            }
            else
            {
                auto post = p;
                // Keep HDR until the last optical pass, including on the FXAA path.
                const bool keepHDR = useMotionVectors() || useDepthOfField();
                post.material = fogParameters(keepHDR ? 1.f : useAutoExposure() ? -1.f : 0.f);
                // Forward writes linear color. The G-Buffer stores square-root encoded albedo.
                const bool debugAlbedo = _meshletView && usesGBuffer();
                if (_meshletView)
                    post.settings.w = debugAlbedo ? 2.f : 1.f;
                else if (showLocalShadows())
                    post.settings.w = 8.f;
                else if (showShadowView())
                    post.settings.w = 7.f;
                else if (showBounce())
                    post.settings.w = 1.f;
                else if (_aoView)
                    post.settings.w = 4.f;
                else if (showContacts() || (useSSR() && _ssrMask))
                    post.settings.w = 3.f;
                else if (volumeView())
                    post.settings.w = float(4 + volumeView());
                auto* input = debugAlbedo ? _targets->gbuffer[0] : showContacts() ? _targets->hdr : sceneColor;
                const auto mode = activeBloom();
                const size_t first = mode == Bloom::Classic ? 1 : 0;
                // Negative values select the new composition. Positive values are diagnostic views.
                if (mode != Bloom::Classic)
                    post.settings.w = mode == Bloom::Lens ? -2.f : -1.f;
                auto* last = mode == Bloom::Lens ? _targets->lens : _targets->bloom[first + 2];
                auto* nearGlow = showLocalShadows() ? _lampAtlas : _targets->bloom[first];
                auto* air = _targets->air;
                auto* middle = _targets->bloom[first + 1];
                if (_unified && _frameKey->output != FrameGraph::Output::Scene)
                {
                    // Vulkan descriptors must remain valid even for branches the shader never takes.
                    // Depth is already sampled, unlike scratch images whose writers were culled.
                    const auto output = _frameKey->output;
                    if ((output == FrameGraph::Output::Surface && !debugAlbedo) || output == FrameGraph::Output::Air)
                        input = _targets->depth;
                    if (output != FrameGraph::Output::Air)
                        air = _targets->depth;
                    if (!showLocalShadows())
                        nearGlow = _targets->depth;
                    middle = last = _targets->depth;
                }
                EX_TRY(frameScreenPass(_post, post, _targets->sceneColor,
                                  {input, _targets->depth, air, nearGlow, middle, last},
                                  useGTAO() ? ScreenMaps::Ambient : ScreenMaps::None,
                                  _exposureSlots[_frameIndex].buffer));
            }
            EX_TRY(gpuCheckpoint(cmd)); // Composite
            return {};
        }

        Result<> recordEffect(Stage stage, size_t index, const Params& p, float phase)
        {
            // Temporal SSR swaps the current image during recording.
            auto* sceneColor = useSSR() ? _targets->ssrColor : _targets->hdr;
            switch (stage)
            {
                case Stage::SSR:
                    if (!_unified)
                        markPass(cmd, _stochasticSSR ? "Stochastic SSR" : "SSR");
                    return reflectScreen(p);
                case Stage::GI:
                    EX_TRY(traceGI(p));
                    EX_TRY(gpuCheckpoint(cmd));
                    EX_TRY(filterGI(p));
                    EX_TRY(gpuCheckpoint(cmd));
                    EX_TRY(resolveGI(p, sceneColor));
                    break;
                case Stage::GITrace:
                    EX_TRY(traceGI(p));
                    break;
                case Stage::GIFilter:
                    EX_TRY(filterGI(p));
                    break;
                case Stage::GIResolve:
                    EX_TRY(resolveGI(p, sceneColor));
                    break;
                case Stage::AOTrace:
                    EX_TRY(traceAO(p));
                    break;
                case Stage::AOTemporal:
                    EX_TRY(filterAO(p));
                    break;
                case Stage::Air:
                    if (!_expanded && useGTAO())
                    {
                        EX_TRY(traceAO(p));
                        EX_TRY(gpuCheckpoint(cmd));
                        if (temporalGTAO())
                        {
                            EX_TRY(filterAO(p));
                            EX_TRY(gpuCheckpoint(cmd));
                        }
                    }
                    EX_TRY(drawAtmosphere(p));
                    break;
                case Stage::Sky:
                    beginFramePass({sceneColor}, _targets->depth, true);
                    EX_TRY(drawSky(p, false));
                    end();
                    if (!_autoLayouts)
                        sampleTogether({sceneColor, _targets->depth});
                    break;
                case Stage::Histogram:
                    markPass(cmd, "Exposure");
                    return buildHistogram(sceneColor);
                case Stage::Exposure:
                    EX_TRY(meterExposure());
                    break;
                case Stage::Rain:
                    EX_TRY(drawRainStreaks(p, sceneColor));
                    break;
                case Stage::Bloom:
                    if (!index || index == SIZE_MAX)
                        markPass(cmd, "Bloom");
                    return drawBloom(sceneColor, p, index);
                case Stage::Composite:
                    return compositeFrame(p, phase, sceneColor);
                case Stage::Velocity:
                    markPass(cmd, "Motion vectors");
                    EX_TRY(motionVectors(_targets->hdr, p));
                    if (!_motionTest)
                        break;
                    if (_cameraPasses)
                        return {};
                    [[fallthrough]];
                case Stage::MotionTest:
                    EX_TRY(drawMotionTest(_targets->hdr));
                    break;
                case Stage::Reconstruct:
                case Stage::Resolve:
                    markPass(cmd, useTSR() ? "TSR" : "TAA");
                    EX_TRY(resolveTAA());
                    break;
                case Stage::FocusPrefilter:
                    return prefilterFocus();
                case Stage::Bokeh:
                    return drawBokeh();
                case Stage::Focus:
                    if (!_cameraPasses)
                    {
                        EX_TRY(prefilterFocus());
                        EX_TRY(drawBokeh());
                    }
                    EX_TRY(depthOfField());
                    break;
                case Stage::MotionTiles:
                    return drawMotionTiles();
                case Stage::MotionNeighbors:
                    return drawMotionNeighbors();
                case Stage::Blur:
                    if (!_cameraPasses)
                    {
                        EX_TRY(drawMotionTiles());
                        EX_TRY(drawMotionNeighbors());
                    }
                    EX_TRY(motionBlur());
                    break;
                case Stage::Drops:
                {
                    // Both scratch targets are free after motion blur. Keep the TAA history clean.
                    auto* target = result == color ? displayMotion() : color;
                    const vec4 lens(_weather.seconds, _dropDensity, _dropRefraction, float(useTAA()));
                    markPass(cmd, "Drops");
                    EX_TRY(cameraPass(_dropletPass, lens, target, {result}));
                    result = target;
                    break;
                }
                default:
                    return fail(ErrorKind::InvalidState, "Unknown frame effect");
            }
            return gpuCheckpoint(cmd);
        }

        Result<> recordSplitFrame(const Params& p, float focalPixels, float phase, Bistro::Visibility& visibility)
        {
            EX_TRY(bindHistogram(false));
            EX_TRY(renderCity(p, focalPixels, visibility));
            EX_TRY(gpuCheckpoint(cmd));
            DynamicUniformSlice constants{};
            if (_compiledGraph && usesGBuffer())
                EX_TRY(drawLightingGraph(p, phase, constants, SIZE_MAX));
            else
                EX_TRY(drawLightingManual(p, phase));
            const auto effect = [&](Stage stage) { return recordEffect(stage, SIZE_MAX, p, phase); };
            if (useSSR())
                EX_TRY(effect(Stage::SSR));
            if (useSSGI())
                EX_TRY(effect(Stage::GI));
            EX_TRY(effect(Stage::Air));
            if (drawSkyBackground())
                EX_TRY(effect(Stage::Sky));
            if (useAutoExposure())
            {
                EX_TRY(effect(Stage::Histogram));
                EX_TRY(effect(Stage::Exposure));
            }
            if (drawRain())
                EX_TRY(effect(Stage::Rain));
            EX_TRY(effect(Stage::Bloom));
            EX_TRY(effect(Stage::Composite));
            if (useMotionVectors())
                EX_TRY(effect(Stage::Velocity));
            if (useTAA())
                EX_TRY(effect(Stage::Resolve));
            if (useDepthOfField())
                EX_TRY(effect(Stage::Focus));
            if (useMotionBlur())
                EX_TRY(effect(Stage::Blur));
            if (drawDroplets())
                EX_TRY(effect(Stage::Drops));
            return {};
        }

        FrameGraph::Output graphOutput() const
        {
            using Output = FrameGraph::Output;
            if (!_passCulling)
                return Output::Scene;
            // Keep the same priority as BistroPost and the G-buffer inspector.
            if (usesGBuffer() && _run.finished && _inspect)
                return Output::Surface;
            if (_meshletView)
                return usesGBuffer() ? Output::Surface : Output::Color;
            if (showLocalShadows())
                return Output::Surface;
            if (showShadowView() || showBounce())
                return Output::Color;
            if (_aoView || volumeView())
                return Output::Air;
            if (showContacts())
                return Output::Contacts;
            if (useSSR() && _ssrMask)
                return Output::Color;
            return Output::Scene;
        }

        FrameGraph::Pins graphPins() const
        {
            FrameGraph::Pins pins{};
            pins.hdr = inspectingImage("HDR lighting");
            pins.ssr = _ssrCapture.enabled() || inspectingImage("Depth pyramid") || inspectingImage("SSR color") ||
                       inspectingImage("SSR receiver") || inspectingImage("SSR reference") ||
                       inspectingImage("SSR history 0") || inspectingImage("SSR history 1");
            pins.air = inspectingImage("Atmosphere") || inspectingImage("GTAO raw") ||
                       inspectingImage("AO history 0") || inspectingImage("AO history 1");
            pins.bloom = inspectingImage("Lens") || inspectingImage("Bloom 0") || inspectingImage("Bloom 1") ||
                         inspectingImage("Bloom 2") || inspectingImage("Bloom 3") ||
                         inspectingImage("Bloom 4") || inspectingImage("Bloom 5");
            return pins;
        }

        size_t inspectedScratch() const
        {
            using F = FrameGraph;
            for (auto id : {F::Air, F::AORaw, F::Packed, F::FarField, F::NearField, F::Tiles, F::Neighbors, F::Scratch})
                if (inspectingImage(Bistro::FrameImageLayouts::name(id)))
                    return id;
            for (size_t i = 0; i < BloomGraph::imageCount; ++i)
                if (inspectingImage(Bistro::FrameImageLayouts::name(F::Glow + i)))
                    return F::Glow + i;
            return SIZE_MAX;
        }

        Result<> bindScratchImages(bool recompiled, const FrameGraph::Key& key)
        {
            if (!_planScratch)
                return {};
            const size_t pinned = inspectedScratch();
            if (!recompiled && _scratchTarget == _targets && pinned == _scratchPinned && _scratchDRS == _drs.enabled)
                return {};

            using F = FrameGraph;
            using Images = Bistro::FrameImageLayouts;
            std::vector<GraphImageLayouts::Request> requests;
            const auto request = [&](size_t slot, unsigned divisor, bool display = false)
            {
                const auto size = display ? extent : _renderExtent;
                const VkExtent2D dims{std::max(1u, size.width / divisor), std::max(1u, size.height / divisor)};
                requests.push_back({slot, dims, hdr, !_shareScratch || pinned == slot, display});
            };

            // History and rotating SSR bindings cannot be discarded at frame start.
            // Camera scratch is either consumed by a later effect or written last.
            request(F::Air, 2);
            request(F::AORaw, 2);
            for (size_t i = 0; i < BloomGraph::levels; ++i)
                request(F::Glow + i, 2u << i);
            request(F::Glow + BloomGraph::lens, 4);
            request(F::NearField, 2, useTSR());
            request(F::Packed, 2, true);
            request(F::FarField, 2, true);
            request(F::Tiles, 8, true);
            request(F::Neighbors, 4, true);
            if (planCameraScratch())
                request(F::Scratch, 1, useTSR());
            EX_ASSIGN(_scratchBlocks, GraphImageLayouts::allocate(_layoutPlan, requests, _multiScratch));
            if (_optimizeScratch)
                EX_ASSIGN(_scratchStats, _scratchPool.optimizeScratch(_physicalDevice, _device, _deviceMemoryProperties,
                                                                     imageBarriers, _layoutPlan, _scratchBlocks, !_drs.enabled));

            std::array<Texture*, F::ImageCount> slots{};
            EX_ASSIGN(_scratchUsage, _scratchPool.bindScratch(_physicalDevice, _device, _deviceMemoryProperties,
                                                               imageBarriers, _scratchBlocks, slots, _packScratch, _reuseScratch,
                                                               _scratchResident > _scratchLimit ? _scratchLimit : UINT64_MAX));
            if (_optimizeScratch)
            {
                _imageOwners.clear();
                for (size_t i = 0; i < _scratchBlocks.size(); ++i)
                {
                    const auto& range = _scratchUsage.ranges[i];
                    auto& owners = _imageOwners[range.heap];
                    if (!owners)
                        owners = std::make_shared<GraphMemoryProfiler::Bindings>();
                    for (const auto& member : _scratchBlocks[i].images)
                        for (const auto life : _layoutPlan.lifetimes[member.slot].ranges)
                            owners->push_back({0, range.offset, slots[member.slot]->bindingBytes(), Images::name(member.slot),
                                               life.first, life.last, passName(_framePlan.steps[life.first].pass.op, key),
                                               passName(_framePlan.steps[life.last].pass.op, key)});
                }
            }
            _targets->air = slots[F::Air];
            _targets->aoRaw = slots[F::AORaw];
            for (size_t i = 0; i < BloomGraph::levels; ++i)
                _targets->bloom[i] = slots[F::Glow + i];
            _targets->lens = slots[F::Glow + BloomGraph::lens];
            _nearField = slots[F::NearField];
            _displayPacked = slots[F::Packed];
            _displayFar = slots[F::FarField];
            _displayTiles = slots[F::Tiles];
            _displayNeighbors = slots[F::Neighbors];
            if (planCameraScratch())
                _displayScratch = slots[F::Scratch];
            _scratchTarget = _targets;
            _scratchPinned = pinned;
            _scratchDRS = _drs.enabled;
            _profiler.memory.targets += _scratchUsage.added;
            _scratchResident += _scratchUsage.added;
            const auto& usage = _scratchUsage;
            const auto mode = _multiScratch ? "auto" : _packScratch ? "packed" : _shareScratch ? "pairs" : "separate";
            if (_optimizeScratch)
                std::printf("Bistro image optimizer %s | first=%llu selected=%llu visited=%zu limited=%d drs=%d\n",
                            _scratchStats.strategy, _scratchStats.first, _scratchStats.selected,
                            _scratchStats.visited, int(_scratchStats.limited), int(_scratchDRS));
            if (_optimizeScratch)
                std::printf("Bistro image cache %s | reused=%zu hits=%zu extended=%zu added=%llu resident=%llu\n",
                            _reuseScratch ? "auto" : "prefix", usage.reused, usage.hits, usage.extended,
                            usage.added, _scratchResident);
            if (_optimizeScratch)
                std::printf("Bistro image budget %s | limit=%llu active=%llu resident=%llu evicted=%zu freed=%llu\n",
                            _memoryManager.images.mode(), _scratchLimit, usage.bytes, _scratchResident, _scratchEvictions, _scratchFreed);
            std::printf("Bistro image pool %s | images=%zu blocks=%zu saved=%llu resident=%llu pinned=%d "
                        "heaps=%zu bytes=%llu padding=%llu groups=%zu largest=%zu | %ux%u\n",
                        mode, usage.images, usage.ranges.size(),
                        usage.saved, _scratchResident, int(pinned != SIZE_MAX), usage.allocations, usage.bytes,
                        usage.padding, usage.groups, usage.largest, _renderExtent.width, _renderExtent.height);
            for (size_t i = 0; i < _scratchBlocks.size(); ++i)
            {
                const auto& block = _scratchBlocks[i];
                const auto& range = usage.ranges[i];
                std::printf("Bistro image region | %s | heap=%zu offset=%llu bytes=%llu members=%zu\n",
                            Images::name(block.images.front().slot), range.heap + 1, range.offset, range.bytes, block.images.size());
                std::string names;
                for (const auto& member : block.images)
                {
                    const auto name = Images::name(member.slot);
                    _debug.name(VK_OBJECT_TYPE_IMAGE, slots[member.slot]->handle(), name);
                    if (!names.empty())
                        names += " + ";
                    names += name;
                }
                if (block.images.size() > 1)
                    std::printf("Bistro image alias | %s\n", names.c_str());
            }
            return {};
        }

        void scratchPanel() const
        {
            const auto& usage = _scratchUsage;
            ImGui::TextDisabled("Image pool   |   %zu images   %zu regions   %zu allocations   %.2f MiB",
                                usage.images, usage.ranges.size(), usage.allocations, Bistro::VideoMemory::mib(usage.bytes));
            const bool poolHovered = ImGui::IsItemHovered();
            ImGui::TextDisabled("Aliasing     |   %zu groups   max %zu images   %.2f MiB saved",
                                usage.groups, usage.largest, Bistro::VideoMemory::mib(usage.saved));
            bool hovered = poolHovered || ImGui::IsItemHovered();
            if (_optimizeScratch && _scratchStats.visited)
            {
                ImGui::TextDisabled("Optimizer    |   %s   %.2f -> %.2f MiB   %zu nodes%s", _scratchStats.strategy,
                                    Bistro::VideoMemory::mib(_scratchStats.first), Bistro::VideoMemory::mib(_scratchStats.selected),
                                    _scratchStats.visited, _scratchStats.limited ? " (limit)" : "");
                hovered |= ImGui::IsItemHovered();
            }
            if (_optimizeScratch)
            {
                ImGui::TextDisabled("Image cache  |   %zu/%zu regions   +%.2f MiB   %.2f MiB resident",
                                    usage.reused, usage.ranges.size(), Bistro::VideoMemory::mib(usage.added),
                                    Bistro::VideoMemory::mib(_scratchResident));
                hovered |= ImGui::IsItemHovered();
            }
            if (_optimizeScratch && _scratchLimit != UINT64_MAX)
            {
                ImGui::TextDisabled("Cache budget |   %s %.2f MiB   %zu evicted   %.2f MiB freed",
                                    _memoryManager.images.mode(), Bistro::VideoMemory::mib(_scratchLimit), _scratchEvictions,
                                    Bistro::VideoMemory::mib(_scratchFreed));
                hovered |= ImGui::IsItemHovered();
            }
            if (!hovered)
                return;
            ImGui::BeginTooltip();
            if (_optimizeScratch)
                ImGui::Text("Last plan (%s)   %zu cached views   %zu new views in cached regions",
                            _reuseScratch ? "auto" : "prefix", usage.hits, usage.extended);
            if (_optimizeScratch)
                ImGui::TextUnformatted("Optimizer compares cold heaps. Image pool includes cached bindings.");
            ImGui::Text("Padding   %llu B", usage.padding);
            ImGui::Text("Inactive heaps   %.2f MiB", Bistro::VideoMemory::mib(_scratchResident - usage.bytes));
            if (_optimizeScratch && _scratchResident > _scratchLimit)
                ImGui::TextUnformatted("Over budget. Active and in-flight heaps stay resident.");
            for (size_t i = 0; i < _scratchBlocks.size(); ++i)
            {
                const auto& block = _scratchBlocks[i];
                const auto& region = usage.ranges[i];
                ImGui::Text("Heap %zu   [%llu, %llu)   %zu images", region.heap + 1,
                            region.offset, region.offset + region.bytes, block.images.size());
                for (const auto& member : block.images)
                {
                    const auto id = member.slot;
                    ImGui::Text("%zu   %-18s%s", i + 1, Bistro::FrameImageLayouts::name(id),
                                id == _scratchPinned ? " pinned" : "");
                    for (auto range : _layoutPlan.lifetimes[id].ranges)
                    {
                        ImGui::SameLine();
                        ImGui::Text("%zu..%zu", range.first + 1, range.last + 1);
                    }
                }
            }
            ImGui::EndTooltip();
        }

        Result<> prepareFrameGraph()
        {
            const bool indirect = _submission != Submission::Direct;
            const auto half = (std::max(_renderExtent.width, _renderExtent.height) + 1) / 2;
            const auto lighting = usesGBuffer() ? *_lightingKey :
                                  LightingGraph::Key{Shading::Forward, Bistro::PassMode::Forward, useContacts(), false};
            FrameGraph::Effects effects{};
            if (_expanded)
            {
                effects.expanded = true;
                effects.temporalSSR = useTemporalSSR();
                effects.reference = captureSSR();
                effects.keepTrace = effects.temporalSSR && (_neuralSSR || effects.reference);
                effects.temporalGI = useSSGI() && _gi.temporal;
                effects.bounceOnly = useSSGI() && _gi.view;
                effects.gtao = useGTAO();
                effects.temporalAO = temporalGTAO();
                effects.sharedAO = effects.temporalAO && _targets->sharedAO();
            }
            FrameGraph::Camera camera{};
            if (_cameraPasses)
            {
                camera.expanded = true;
                camera.tsr = useTSR();
                camera.scaled = camera.tsr && _targets->sceneColor != color;
                camera.motionTest = useMotionVectors() && _motionTest;
                camera.motionView = useTAA() && _motionView;
                camera.wind = useMotionVectors() && useWind();
            }
            const auto output = graphOutput();
            const auto pins = output == FrameGraph::Output::Scene ? FrameGraph::Pins{} : graphPins();
            const FrameGraph::Key key{
                indirect ? _cullingKey : std::nullopt, indirect ? _commandSizes : CullingGraph::Sizes{},
                lighting, activeBloom(), uint32_t(std::bit_width(half)), useSpd(), useSSR(), useSSGI(),
                drawSkyBackground(), useAutoExposure(), drawRain(), useMotionVectors(), useTAA(),
                useDepthOfField(), useMotionBlur(), drawDroplets(), needsSurfaceData(), effects, camera, output, pins};
            if (_frameKey == key)
                return bindScratchImages(false, key);
            EX_ASSIGN(_framePlan, FrameGraph::compile(key, _cullingPlan, _lightingPlan, _bloomPlans[size_t(key.bloom)]));
            if (_autoLayouts)
            {
                EX_ASSIGN(_layoutPlan, Bistro::FrameImageLayouts::compile(key, _framePlan, _cullingPlan, _lightingPlan,
                                                                         _bloomPlans[size_t(key.bloom)]));
                std::printf("Bistro image plan | writes=%zu reads=%zu mips=%zu inPlace=%zu\n",
                            _layoutPlan.writes, _layoutPlan.reads, _layoutPlan.mipBarriers, _layoutPlan.inPlace);
            }
            EX_TRY(bindScratchImages(true, key));
            _frameKey = key;
            _bufferOwners.clear();
            std::printf("Bistro pass culling %s | declared=%zu live=%zu culled=%zu pinned=%d\n",
                        _passCulling ? "on" : "off", _framePlan.steps.size() + _framePlan.culled,
                        _framePlan.steps.size(), _framePlan.culled, int(pins != FrameGraph::Pins{}));
            for (const auto& op : _framePlan.skipped)
                std::printf("Bistro culled | %s %zu\n", passName(op), op.index);
            std::printf("Bistro unified plan | passes=%zu edges=%zu barriers=%zu buffers=%zu images=%zu\n",
                        _framePlan.steps.size(), _framePlan.edges, _framePlan.bufferBarriers,
                        _framePlan.transientBuffers.size(), _framePlan.transients.size());
            return {};
        }

        // Resolve physical resources per boundary. SSR can swap its color image and shadow
        // history rotates during recording. Cached plans must not retain either pointer.
        Texture* frameImage(size_t id) const
        {
            using F = FrameGraph;
            if (id < LightingGraph::Count)
                return lightingSlots()[id];
            if (id >= F::Glow && id < F::Glow + BloomGraph::levels)
                return _targets->bloom[id - F::Glow];
            switch (id)
            {
                case F::Glow + BloomGraph::lens: return _targets->lens;
                case F::Composite: return _targets->sceneColor;
                case F::Pyramid: return _targets->pyramid;
                case F::Atlas: return _targets->atlas;
                case F::Air: return _targets->air;
                case F::Trace:
                case F::Reflected: return _targets->ssrColor;
                case F::Reference: return _targets->ssrReference;
                case F::SSRHistory: return _targets->ssrHistory[_ssrFrame & 1];
                case F::PreviousSSR: return previousSSR();
                case F::PreviousReceiver: return previousReceiver();
                case F::Receiver: return _targets->ssrReceiver;
                case F::GIHistory: return filteredGI();
                case F::PreviousGI: return previousGI();
                case F::AORaw: return _targets->aoRaw;
                case F::AOHistory: return _targets->aoHistory[_aoFrame & 1];
                case F::PreviousAO: return previousAO();
                case F::PreviousTAA: return previousTAA();
                case F::Display: return color;
                case F::DisplayMotion: return _displayMotion;
                case F::Packed: return _displayPacked;
                case F::FarField: return _displayFar;
                case F::NearField: return _nearField;
                case F::Tiles: return _displayTiles;
                case F::Neighbors: return _displayNeighbors;
                case F::Scratch: return cameraScratch();
                default: return nullptr;
            }
        }

        Result<> prepareFrameImages(const Params& p, FrameGraph::Op op)
        {
            if (op.index)
                return {};
            if (op.stage == Stage::Lighting)
                return prepareLightingImages(p);
            if (op.stage == Stage::MaxDepth || op.stage == Stage::MinDepth)
                return preparePyramid(op.stage == Stage::MaxDepth && useSpd());
            return {};
        }

        const char* passName(FrameGraph::Op op) const { return passName(op, *_frameKey); }

        const char* passName(FrameGraph::Op op, const FrameGraph::Key& key) const
        {
            const auto [stage, index] = op;
            auto* name = FrameGraph::name(stage);
            if (stage == Stage::Focus && key.camera.expanded)
                name = "DOF resolve";
            if (stage == Stage::GIFilter)
                name = key.effects.temporalGI ? "SSGI temporal" : "SSGI spatial";
            if (stage == Stage::Cull)
                name = CullingGraph::name(_cullingPlan.steps[index].pass.op.action);
            if (stage == Stage::Lighting)
                name = LightingGraph::name(_lightingPlan.steps[index].pass.op);
            if (stage == Stage::Bloom)
                name = BloomGraph::name(_bloomPlans[size_t(key.bloom)].steps[index].pass.op);
            return name;
        }

        void frameGraphPanel() const
        {
            if (!_unified || !_frameKey || !ImGui::TreeNode("Frame graph",
                    "Unified frame graph   |   %zu passes   %zu edges   %zu buffer barriers",
                    _framePlan.steps.size(), _framePlan.edges, _framePlan.bufferBarriers))
                return;
            if (_framePlan.culled)
            {
                ImGui::TextDisabled("Culled %zu / %zu   (hover for passes)", _framePlan.culled,
                                    _framePlan.steps.size() + _framePlan.culled);
                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted("Unused by this output or external readers");
                    for (const auto& op : _framePlan.skipped)
                        ImGui::Text("%s [%zu]", passName(op), op.index);
                    ImGui::EndTooltip();
                }
            }
            if (_autoLayouts)
                ImGui::TextDisabled("Image plan | Writes %zu   Reads %zu   Mip barriers %zu   In-place %zu",
                                    _layoutPlan.writes, _layoutPlan.reads, _layoutPlan.mipBarriers, _layoutPlan.inPlace);
            else
                ImGui::TextDisabled("Image layouts | Local recorders");
            for (size_t i = 0; i < _framePlan.steps.size(); ++i)
            {
                const auto& step = _framePlan.steps[i];
                const auto [stage, index] = step.pass.op;
                auto* name = passName(step.pass.op);
                const bool alias = _frameKey->culling && _poolCommands &&
                                   _commandPools[_frameIndex].layout().handoffs.contains(i);
                const bool atlas = stage == Stage::MaxDepth && _frameKey->spd;
                const bool mip = !atlas && (stage == Stage::MaxDepth || stage == Stage::MinDepth);
                if (atlas)
                    name = "Max depth (SPD)";
                ImGui::BeginGroup();
                ImGui::Text("%2zu  %-19s", i + 1, name);
                if (mip)
                {
                    ImGui::SameLine(135);
                    ImGui::Text("mip %zu", index);
                }
                ImGui::SameLine(200);
                ImGui::Text("Deps %2zu   Buffer barriers %zu %s", step.predecessors.size(),
                            step.bufferBefore.size(), alias ? "+ alias" : "");
                ImGui::EndGroup();
                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::Text("Pass %zu   /   %s", i + 1, FrameGraph::name(stage));
                    if (mip)
                        ImGui::Text("Level %zu", index);
                    if (alias)
                        ImGui::TextUnformatted("Memory barrier before reusing buffer storage");
                    if (_autoLayouts)
                    {
                        const auto describe = [](const char* when, const auto& barriers)
                        {
                            for (const auto& b : barriers)
                            {
                                const auto* image = Bistro::FrameImageLayouts::name(b.slot);
                                if (b.publishMip != VK_REMAINING_MIP_LEVELS)
                                    ImGui::Text("%s  %-16s  GENERAL mip %u -> compute", when, image, b.publishMip);
                                else if (!b.required(b.previous))
                                    ImGui::TextDisabled("%s  %-16s  Already sampled", when, image);
                                else
                                    ImGui::Text("%s  %-16s  %s -> %s", when, image,
                                                string_VkImageLayout(b.previous), string_VkImageLayout(b.layout));
                            }
                        };
                        describe("Before", _layoutPlan.steps[i].before);
                        describe("After", _layoutPlan.steps[i].after);
                    }
                    for (auto dep : step.predecessors)
                        ImGui::Text("  <- %zu  %s", dep + 1, FrameGraph::name(_framePlan.steps[dep].pass.op.stage));
                    ImGui::EndTooltip();
                }
            }
            ImGui::TreePop();
        }

        Result<> recordFrameGraph(const Params& p, float focalPixels, float phase, Bistro::Visibility& visibility)
        {
            EX_TRY(prepareFrameGraph());
            if (_optimizeScratch)
                _scratchPool.touch(_scratchUsage, _graphTimeline.issued);
            const bool indirect = _frameKey->culling.has_value();
            Bistro::IndirectFrame empty{};
            auto& slot = indirect ? _indirectFrames[_frameIndex] : empty;
            const bool pooled = indirect && _poolCommands;
            if (_poolCommands && !_indirectFrames.empty())
                EX_TRY(bindCommandPool(_indirectFrames[_frameIndex]));
            else if (_optimizeScratch)
                balanceGraphMemory(0);
            EX_TRY(bindHistogram(pooled));
            const auto slots = frameBuffers(slot);
            if (!slot.temporal && !slot.hiz)
                EX_TRY(prepareDepth(p, nullptr)); // Empty depth timings for direct and single-stream draws.

            // The raw trace stays in the same image when spatial SSR rotates its output binding.
            // TAA advances its history index before the final publication barrier.
            const auto resolve = [this, trace = _targets->ssrColor, history = _taaHistory[_taaFrame & 1]](size_t id)
            {
                if (id == FrameGraph::Resolved)
                    return history;
                return id == FrameGraph::Trace ? trace : frameImage(id);
            };
            auto& timing = _timingSlots[_frameIndex];
            FrameGraph::applyCulling(timing, _framePlan, _lightingPlan);
            if (!timing.ssr)
                _ssrFrame = _ssrSequence = 0;
            if (timing.skipAir)
                _aoFrame = 0;
            const auto reflection = _expanded && timing.ssr ? reflectionParams(p) : p;
            const auto& effects = _frameKey->effects;
            DynamicUniformSlice constants{};
            for (size_t i = 0; i < _framePlan.steps.size(); ++i)
            {
                const auto& step = _framePlan.steps[i];
                if (pooled)
                    aliasHandoff(i);
                if (!step.pass.buffers.empty())
                    EX_TRY(recordBufferBarriers(step, slots));
                if (step.pass.op.stage == Stage::SSRSpatial)
                    prepareSpatialSSR(effects.keepTrace);
                if (_autoLayouts)
                {
                    EX_TRY(prepareFrameImages(p, step.pass.op));
                    EX_TRY(recordImageBarriers(_layoutPlan.steps[i].before, resolve));
                }
                const auto [stage, index] = step.pass.op;
                switch (stage)
                {
                    case Stage::Direct:
                        EX_TRY(drawDirect(p, focalPixels, visibility));
                        end();
                        EX_TRY(publishCity());
                        EX_TRY(gpuCheckpoint(cmd));
                        break;
                    case Stage::Cull:
                    {
                        const auto op = _cullingPlan.steps[index].pass.op;
                        EX_TRY(recordCullingStep(op, p, slot, visibility));
                        if (op.action == CullingGraph::Action::Host)
                        {
                            finishIndirect(slot);
                            EX_TRY(publishCity());
                            EX_TRY(gpuCheckpoint(cmd));
                        }
                        break;
                    }
                    case Stage::MaxDepth:
                    case Stage::MinDepth:
                        if (stage == Stage::MinDepth && index == 0)
                            markPass(cmd, _stochasticSSR ? "Stochastic SSR" : "SSR");
                        EX_TRY(buildPyramid(stage == Stage::MinDepth, index));
                        if (step.pass.checkpoint)
                            EX_TRY(gpuCheckpoint(cmd));
                        break;
                    case Stage::SSRReference:
                    case Stage::SSRTrace:
                        EX_TRY(traceReflections(reflection, stage == Stage::SSRReference));
                        if (step.pass.checkpoint)
                            EX_TRY(gpuCheckpoint(cmd));
                        break;
                    case Stage::SSRTemporal:
                        EX_TRY(temporalReflections(reflection));
                        EX_TRY(gpuCheckpoint(cmd));
                        break;
                    case Stage::SSRSpatial:
                        EX_TRY(spatialReflections(reflection, effects.reference));
                        EX_TRY(gpuCheckpoint(cmd));
                        break;
                    case Stage::SSR:
                        // Publish the trace before the temporal pass swaps the color binding.
                        if (_autoLayouts)
                        {
                            EX_TRY(reflectScreen(p, _layoutPlan.steps[i].after));
                            continue;
                        }
                        EX_TRY(reflectScreen(p));
                        break;
                    case Stage::Lighting:
                        EX_TRY(drawLightingGraph(p, phase, constants, index));
                        break;
                    case Stage::Contacts:
                        EX_TRY(drawLightingManual(p, phase));
                        break;
                    default:
                        EX_TRY(recordEffect(stage, index, p, phase));
                        break;
                }
                if (_autoLayouts)
                    EX_TRY(recordImageBarriers(_layoutPlan.steps[i].after, resolve));
            }
            return {};
        }

        Result<> drawSample() override
        {
            EX_TRY(_ssrCapture.complete(_frameIndex));
            // VulkanSampleApp supplies the global F10 switch each frame. Record only the
            // effective frustum test in the queue, independently of Hi-Z and task cones.
            if (_masterCulling != _stats.queue.frustumCulling)
            {
                _masterCulling = _stats.queue.frustumCulling;
                if (!_run.finished && _run.submitted)
                    restart();
                else
                    resetHistory();
            }
            _stats.queue.frustumCulling = _masterCulling && _frustumEnabled;

            markPass(cmd, "Bistro setup");
            EX_TRY(selectResolution());
            result = _targets->sceneColor;
            // Start each shot in the original draw order. A cut has no useful temporal coherence.
            // A fixed view has no cuts at the tour's quarter points.
            const float cursor = _run.finished ? _preview * std::size(shots)
                                               : _fixedCamera ? 0.f : _run.position() * std::size(shots);
            if (!useTAA())
                _taaFrame = 0;
            if (!useMotionVectors())
                _motionFrame = 0;
            if (_run.finished)
                _weather.seconds += _previewDelta;
            else
                _weather.seconds = float(_run.submitted) / 60.f;
            const auto p = camera(cursor);
            // Complete the static table before any bindless draw, including when POM is disabled.
            if (!_heightReady)
            {
                for (const auto& m : _materials)
                    if (m.depthMap)
                        EX_TRY(screenPass(_heightBake, p, m.depthMap, {m.normal}));
                _heightReady = true;
                _heightBakes += _heightCount;
            }
            // Capture the phase before denoiseShadows advances the history for the next frame.
            const float phase = checkerboardShadows() ? Bistro::shadowPhase(_renderExtent, _shadowFrame) : 0.f;
            Bistro::Visibility visibility;
            EX_TRY(prepareGBuffer());
            EX_TRY(prepareScreenImages());
            EX_TRY(prepareCameraImages());
            if (usesGBuffer())
                EX_TRY(prepareLightingGraph());
            markPass(cmd, "City geometry and raster shadows");
            EX_TRY(prepareCity(p));
            const float focalPixels = .5f * float(_renderExtent.height) / std::tan(.5f * radians(verticalFov));
            _histogram = nullptr;
            _graphTimeline.record(_frameIndex);
            if (_submission != Submission::Direct)
                EX_TRY(prepareIndirectFrame(p, focalPixels));
            else if (!_unified && _poolCommands && !_indirectFrames.empty())
                EX_TRY(bindCommandPool(_indirectFrames[_frameIndex]));
            if (!useSSGI())
                _giFrame = 0;
            if (!useAutoExposure())
                _meterValid = false;
            _timingSlots[_frameIndex] = {{}, passMode(), _rayEnabled && _profileShadows,
                                         useSSR(), useTemporalSSR(), useGTAO(), temporalGTAO(), useTAA(), useContacts(),
                                         useVolumetrics(), drawSkyBackground(), useAutoExposure(), activeBloom(),
                                         useGrading(), useDepthOfField(), useMotionBlur(), useSSGI(), useCSM(),
                                         drawRain(), drawDroplets(), useTSR()};
            if (_unified)
                EX_TRY(recordFrameGraph(p, focalPixels, phase, visibility));
            else
                EX_TRY(recordSplitFrame(p, focalPixels, phase, visibility));
            if (_optimizeScratch || (_poolCommands && !_indirectFrames.empty()))
            {
                reportGraphMemory();
                EX_TRY(_memoryPanel.comparison.captureRequested(_memoryProfile.latest()));
            }
            // The LUT is independent of the scene, exposure, temporal histories and viewport size.
            if (useGrading() && _grade.dirty)
                EX_TRY(bakeGrading());
            const bool recording = !_run.finished && _run.submitted < _run.warmup + _run.samples;
            if (_drs.enabled && useTAA() && (recording || _run.finished))
                _resolutionSlots[_frameIndex] = {_activeLevel, recording && _run.submitted >= _run.warmup};
            if (recording)
            {
                _pending[_frameIndex] = visibility;
                ++_run.submitted;
            }
            return {};
        }

        DescriptorHeaps::Stats _heapStats{};
        Submission _submission = Submission::Direct;
        bool _performanceProfile{};
        static constexpr const char* meshletViews[] = {"off", "id", "lod", "fill"};
        static constexpr const char* triangleModes[] = {"off", "on", "stats"};
        static constexpr const char* hizModes[] = {"legacy", "coarse", "adaptive"};
        static constexpr const char* hizBoundsNames[] = {"aabb", "sphere", "hybrid"};
        static constexpr const char* occlusionScopes[] = {"meshlet", "primitive", "hierarchical"};
        int _hizMode{}, _hizBounds{}, _occlusionScope{};
        int _triangleMode{}, _meshletView{};
        float _pixelPad{};
        bool _canCountTriangles{};
        uint32_t _meshGroupSize = 32, _taskGroupSize = 32;
        bool _canTask{}, _testCones{}, _forceSingle{}, _atomicTask{};
        bool _packedPayload{}, _canSwitchPayload{};
        bool _canCompact{}, _canHiZ{}, _historyValid{}, _packedHistory{};
        size_t _lastShot{};
        bool _playingTrack{}, _measuredTrack{};
        uint32_t _maxIndirectCount{};
        Buffer *_meshletGroups{}, *_meshlets{}, *_meshData{};
        Bistro::MeshPrimitiveQueries _meshQueries;
        PFN_vkCmdDrawMeshTasksIndirectEXT _drawMesh{};
        uint32_t _meshletCount{};
        std::vector<uint32_t> _batchMaterials;
        Buffer *_gpuGroups{}, *_gpuPrimitives{}, *_gpuMaterials{};
        std::vector<Bistro::IndirectFrame> _indirectFrames;
        TransientBufferCache _commandPools;
        GraphMemoryManager _memoryManager;
        GraphMemoryProfiler _memoryProfile;
        std::map<size_t, std::shared_ptr<GraphMemoryProfiler::Bindings>> _imageOwners;
        std::vector<GraphMemoryProfiler::Owners> _bufferOwners;
        Bistro::GraphMemoryPanel _memoryPanel;
        std::optional<GraphMemoryManager::Stats> _lastMemory;
        VkDeviceSize _graphPeak{}, _graphFreed{};
        size_t _graphEvictions{};
        VkDeviceSize _commandLimit = GraphMemoryBudget::bufferLimit;
        CullingGraph::Sizes _commandSizes{};
        bool _poolCommands{}, _reuseCommands{};
        Kernel<Bistro::CullCamera> _cull{"BistroCull.comp"};
        Kernel<uvec4> _gather{"BistroGather.comp"};
        Kernel<Bistro::CullCamera> _occluders{"BistroOccluders.comp"};
        bool _canDepthPyramid{}, _ssr = true, _ssrMask{};
        float _ssrDistance = 36.f;
        bool _temporalSSR = true;
        bool _stochasticSSR{};
        uint32_t _ssrSequence{};
        std::string _ssrMode = Bistro::environment("EUGENIX_BISTRO_SSR_DENOISER");
        Bistro::SSRCapture _ssrCapture;
        bool _neuralSSR{};
        std::array<Buffer*, 2> _ssrWeights{}; // Mirror and stochastic GGX.
        static constexpr const char* volumeModes[] = {"on", "scatter", "transmittance"};
        Bistro::DepthOfField _dof;
        float _focus = 15.f;
        Texture* _nearField{};
        Pass<FocusFrame> _dofPrefilter{{"screen.vert", "BistroDofPrefilter.frag"}};
        Pass<FocusFrame> _bokeh{{"screen.vert", "BistroBokeh.frag"}};
        Pass<FocusFrame> _dofResolve{{"screen.vert", "BistroDofResolve.frag"}};
        Bistro::ColorGrading _grade;
        Texture* _gradeLut{};
        std::vector<ExposureSlot> _exposureSlots;
        Buffer *_histogram{}, *_fallbackHistogram{}, *_exposureHistory{};
        std::optional<vec4> _meterReading;
        bool _autoExposure = true, _traceExposure{}, _meterValid{};
        float _previewDelta{}, _compensation{}, _darkRate = 1.5f, _brightRate = 4.f;
        static constexpr const char* skyModes[] = {"physical", "sunset", "night"};
        bool _physicalSky = true;
        int _skyMode{};
        std::optional<float> _skySunY;
        uint32_t _skyBuilds{};
        bool _volumetrics = true;
        bool _godRays{};
        float _shaftStrength = 1.f;
        static constexpr uint32_t cloudShadowSize = 512;
        Texture* _cloudShadow{};
        std::optional<vec2> _shadowCenter;
        uint32_t _cloudShadowBuilds{};
        Pass<Params> _shadowBake{{"screen.vert", "BistroCloudShadow.frag"}};
        int _volumeView{};
        float _fogFalloff = .15f, _anisotropy = .6f;
        Bistro::CascadedShadows _csm;
        Texture* _staticCascades{};
        Bistro::Weather _weather;
        bool _droplets{};
        float _dropDensity = .72f, _dropRefraction = 1.f;
        Pass<vec4> _dropletPass{{"screen.vert", "BistroDroplets.frag"}};
        Texture* _cloudNoise{};
        bool _noiseReady{};
        uint32_t _noiseBuilds{};
        Pass<Params> _noiseBake{{"screen.vert", "BistroCloudNoise.frag"}};
        Pass<Params> _rain{{"BistroRain.vert", "BistroRain.frag"}};
        bool _allowLampMaps{}, _initialShelter{}, _hasShelter{};
        LocalShadows _local;
        Texture *_lampAtlas{}, *_initialLampAtlas{};
        bool _pcss = true;
        float _pcssRadius = .5f;
        bool _contacts = true, _contactView{};
        float _contactLength = .45f, _contactStrength = .85f;
        Pass<Params> _contactPass{{"screen.vert", "BistroContact.frag"}};
        VkExtent2D _renderExtent{};
        int _tsr{}, _activeLevel{};
        Resolution _drs;
        std::vector<Resolution::Sample> _resolutionSlots;
        std::vector<Bistro::PassLayout> _timingSlots;
        std::array<SceneTargets, Resolution::scales.size()> _targetSets{};
        SceneTargets* _targets{};
        TransientImagePool _transients, _scratchPool;
        bool _planScratch{}, _shareScratch{}, _packScratch{}, _multiScratch{};
        enum class Effect { None, AO, Bloom, Blur, Direct, Mdi, Restore };
        std::optional<Submission> _replaySubmission;
        std::deque<Effect> _effectReplay;
        bool _optimizeScratch{}, _reuseScratch{}, _scratchDRS{};
        GraphImageOptimizer::Stats _scratchStats{};
        const SceneTargets* _scratchTarget{};
        size_t _scratchPinned = SIZE_MAX;
        GraphImageBudget _graphTimeline;
        size_t _scratchEvictions{};
        VkDeviceSize _scratchLimit = GraphMemoryBudget::imageLimit;
        VkDeviceSize _scratchResident{}, _scratchFreed{};
        std::vector<GraphImageLayouts::Allocation> _scratchBlocks;
        TransientImagePool::Usage _scratchUsage{};
        bool _aliasing{}, _graphAliasing{};
        Texture *_displayMotion{}, *_displayScratch{};
        Texture *_displayTiles{}, *_displayNeighbors{}, *_displayPacked{}, *_displayFar{};
        Pass<TemporalFrame> _tsrResolve{{"screen.vert", "BistroTSR.frag"}};
        Pass<TemporalFrame> _tsrMotion{{"screen.vert", "BistroTSRMotion.frag"}};
        static constexpr const char* specularModes[] = {"off", "classic", "filtered"};
        int _specularAA = 2;
        Pass<Params> _heightBake{{"screen.vert", "BistroHeight.frag"}};
        static constexpr const char* pomModes[] = {"off", "low", "on", "high"};
        static constexpr float pomScale[] = {0.f, .5f, 1.f, 1.5f};
        int _pom = 2;
        bool _pomShadows = true;
        uint32_t _heightCount{}, _heightBakes{};
        bool _heightReady{};
        static constexpr const char* biasModes[] = {"auto", "0", "-0.5", "-1", "0.5", "1"};
        static constexpr float biasValues[] = {0.f, -.5f, -1.f, .5f, 1.f};
        static_assert(IM_ARRAYSIZE(biasModes) == IM_ARRAYSIZE(biasValues) + 1);
        unsigned _requestedAF = 4;
        int _biasMode{};
        bool _taa = true, _stability = true;
        float _taaSharpen = .35f;
        Bistro::MotionBlur _blur;
        Pass<ShutterFrame> _motionTiles{{"screen.vert", "BistroMotionTiles.frag"}};
        Pass<ShutterFrame> _motionNeighbors{{"screen.vert", "BistroMotionNeighbors.frag"}};
        Pass<ShutterFrame> _motionBlur{{"screen.vert", "BistroMotionBlur.frag"}};
        uint32_t _taaFrame{}, _motionFrame{};
        vec2 _jitterUV{};
        mat4 _stableVP{1.f}, _previousMotionVP{1.f};
        vec4 _previousWind{};
        std::array<Texture*, 2> _taaHistory{};
        bool _motionView{}, _motionTest{};
        Pass<MotionFrame> _motion{{"screen.vert", "BistroMotion.frag"}};
        Pass<MotionTest> _motionTestPass{{"screen.vert", "BistroMotionTest.frag"}};
        Pass<TemporalFrame> _taaResolve{{"screen.vert", "BistroTAA.frag"}};

        Bistro::ScreenSpaceGI _gi;
        uint32_t _giFrame{};
        mat4 _previousGiVP{1.f};
        Pass<Params> _giTrace{{"screen.vert", "BistroSSGI.frag"}};
        Pass<Reprojection> _giFilter{{"screen.vert", "BistroSSGIFilter.frag"}};
        Pass<Params> _giResolve{{"screen.vert", "BistroSSGIResolve.frag"}};
        int _aoMode = 2;
        bool _aoView{};
        float _aoRadius = 1.3f;
        uint32_t _aoFrame{};
        mat4 _previousAOVP{1.f};
        Pass<Params> _gtao{{"screen.vert", "BistroGTAO.frag"}};
        Pass<Reprojection> _gtaoTemporal{{"screen.vert", "BistroGTAOTemporal.frag"}};

        uint32_t _ssrFrame{};
        mat4 _previousSSRVP{1.f};
        Pass<Params> _ssrSpatial{{"screen.vert", "BistroSSRSpatial.frag"}};
        Buffer* _spdScratch{};
        bool _canSpd{}, _requestSpd{};

        Mesh _city, _quad;
        std::vector<Bistro::Material> _materials;
        std::vector<Bistro::Part> _primitives, _groups;
        uint32_t _totalTriangles{};
        std::string _textureMode;
        uint32_t _bc5{}, _bc7Srgb{}, _bc7Linear{}, _rgba{}, _fallbackCount{};
        std::string _packing;
        bool _packMeshlets{}, _nativeFetch{};
        Bistro::ConeLayout _cones;
        uint32_t _coneCount{};
        Bistro::MeshletOrder _meshletOrder{};
        Bistro::MeshletBuild _meshletBuild{};
        uint32_t _maxTriangles = Bistro::MeshletBuilder::defaultTriangles;
        Bistro::MeshletData::Lod0Stats _lod0;
        Bistro::MeshletData::HybridStats _hybrid;
        vec3 _positionStep{1.f};
        VkDeviceSize _vertexSavings{}, _meshletSavings{};
        const char* _optimization = "full";
        Bistro::LodWeightProfile _lodProfile = Bistro::lodWeightProfiles.front();
        Geometry::LodGeneration _lodGeneration = Geometry::LodGeneration::Independent;
        Geometry::LodErrorMode _lodError = Geometry::LodErrorMode::Standard;
        std::array<uint32_t, 2> _lodPrimitives{};
        Geometry::MeshOptimizationStats _traffic;
        std::string _indexFilter;
        Bistro::IndexFilterStats _filtering;
        std::string _vertexRemap;
        Bistro::VertexRemapStats _remapping;
        Bistro::GeometryCache _geometryCache;
        Bistro::RayLod _rayLod;
        bool _byMaterial{}, _autoLod{};
        bool _masterCulling = true, _frustumEnabled = true, _occlusionEnabled = true;
        float _lodPixels = 1.f;
        bool _sphereLod{};
        static constexpr const char* frustumBoundsNames[] = {"aabb", "sphere", "symmetric"};
        int _frustumBounds{};
        bool _profileCulling = true;
        bool _profileShadows = true;
        Render::RenderQueue _queue;
        Texture *_skyView{}, *_probe{}, *_probeDepth{}, *_shadow{};
        static constexpr size_t classicLevels = BloomGraph::classicLevels;
        std::optional<FrameGraph::Key> _frameKey;
        FrameGraph::Plan _framePlan;
        GraphImageLayouts::Plan _layoutPlan;
        bool _passCulling{};
        bool _expanded{}, _cameraPasses{}, _autoLayouts{}, _unified{}, _compiledGraph{}, _compiledBuffers{}, _subresources{};
        Bistro::PyramidGraph::Plan _probePlan, _pyramidPlan;
        std::optional<CullingGraph::Key> _cullingKey;
        CullingGraph::Plan _cullingPlan;
        std::optional<LightingGraph::Key> _lightingKey;
        LightingGraph::Plan _lightingPlan;
        std::array<BloomGraph::Plan, std::size(bloomModes)> _bloomPlans;
        std::optional<Bloom> _loggedBloom;
        Bloom _bloomMode = Bloom::Lens;
        float _bloomThreshold = .95f, _bloomKnee = .5f, _bloomRadius = 1.f;
        float _streaks = .045f, _ghosts = .012f;
        Shading _shading{};
        bool _canTrace{}, _rayEnabled{}, _soft{}, _checkerboard{};
        Bistro::BuildPreference _buildPreference = Bistro::BuildPreference::Trace;
        Bistro::ShadowAlpha _shadowAlpha{};
        bool _canOmm{}, _omm{}, _compactBlas{};
        bool _canClas{}, _clas{}, _packClas{};
        Bistro::ClusterGeometry _clusterGeometry;
        float _sunRadius = .5f;
        uint32_t _shadowFrame{};
        mat4 _previousVP{1.f};
        std::unique_ptr<Bistro::RayScene> _rays;
        uint32_t _maxLightGroup{};
        int _inspect{};
        Pass<Params> _sunPass{{"BistroShadow.vert", "BistroShadow.frag"}};
        Pass<Params> _capture{{"Bistro.vert", "BistroProbe.frag"}};
        Pass<Params> _surface{{"Bistro.vert", "Bistro.frag"}};
        Pass<Params> _taskSurface{{"BistroTask.mesh", "BistroTask.frag"}};
        Pass<Params> _meshSurface{{"Bistro.mesh", "BistroBindless.frag"}};
        Pass<Params> _bindless{{"BistroBindless.vert", "BistroBindless.frag"}};
        Pass<Params> _depthOnly{{"BistroBindless.vert", "BistroDepth.frag"}};
        Pass<Params> _lighting{{"screen.vert", "BistroDeferred.frag"}};
        Pass<Params> _inspector{{"screen.vert", "BistroInspect.frag"}};
        Pass<Params> _skyBake{{"screen.vert", "BistroSkyView.frag"}};
        Pass<Params> _sky{{"BistroSky.vert", "BistroSky.frag"}};
        Pass<Params> _atmosphere{{"screen.vert", "BistroAir.frag"}};
        Pass<Params> _down{{"screen.vert", "BistroBloom.frag"}};
        Pass<vec4> _bloomDown{{"screen.vert", "BistroBloomDown.frag"}};
        Pass<vec4> _bloomUp{{"screen.vert", "BistroBloomUp.frag"}};
        Pass<vec4> _lensPass{{"screen.vert", "BistroLens.frag"}};
        Pass<Params> _post{{"screen.vert", "BistroPost.frag"}};
        Bistro::Measurement _run;
        Bistro::Viewpoint _viewpoint;
        std::optional<Eugenix::Scene::Camera> _fixedCamera;
        std::optional<PipelineStats> _lastReload;
        Bistro::GpuProfiler _profiler;
        double _nextMemoryUpdate{};
        std::vector<std::optional<Bistro::Visibility>> _pending;
        bool _panelVisible{}, _paused{}, _lightingReady{};
        bool _pbr = true, _ibl = true;
        float _iblIntensity = 1.25f;
        int _probeMode = 2;
        uint32_t _localCaptures{};
        std::array<Texture*, localProbeCount> _localMaps{};
        bool _iblReady{}, _lutReady{}, _localReady{};
        uint32_t _iblBuilds{}, _lutBuilds{};
        Texture *_irradiance{}, *_prefilter{}, *_brdfLut{};
        float _preview{}, _exposure = 1.f, _glow = .085f, _haze = 1.f;
    };
} // namespace Eugenix::Vulkan::Tutorial
