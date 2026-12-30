#pragma once

#include "OpacityMicromap.h"
#include "ClusterBuild.h"
#include "RayBuild.h"
#include "Render/Vulkan/AccelerationStructure.h"
#include "Render/Vulkan/RayTracingEncoder.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One static BLAS for the whole street, independent of camera culling and draw submission.
    class RayScene
    {
        static constexpr uint32_t capacity = 256; // BistroRay.comp
        static constexpr VkBufferUsageFlags addressable = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        struct Temporary
        {
            Buffer positions, instance;
            AccelerationBuffer scratch;
            std::unique_ptr<ClusterBuild> clusters;
            AccelerationBuild bottom, top;
            AccelerationStructure destination; // Only populated during the compact copy.
            std::optional<uint32_t> frame;
        };

        const VulkanDeviceInfo& vk;
        VkDevice device{};
      public:
        std::unique_ptr<OpacityMicromap> opacity;

      private:
        // Reverse destruction order keeps the BLAS inputs alive until the TLAS is gone.
        AccelerationBuffer clas;
        std::unique_ptr<Temporary> temp;
        AccelerationStructure bottom, top;
        GpuQueryPool sizeQuery;

        static constexpr auto stage = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
        static constexpr auto read = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
        static constexpr auto write = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        static constexpr auto compactSize = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;

        static auto limits(VkPhysicalDevice gpu)
        {
            VkPhysicalDeviceAccelerationStructurePropertiesKHR acceleration{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &acceleration;
            vkGetPhysicalDeviceProperties2(gpu, &props);
            return acceleration;
        }

        // A compact copy has a new device address. Rebuild the same one-instance TLAS
        // in place, keeping the descriptor table and pipeline layout intact.
        Status prepareTop(const AccelerationStructure& blas)
        {
            VkAccelerationStructureInstanceKHR instance{};
            for (int i = 0; i < 3; ++i)
                instance.transform.matrix[i][i] = 1.f;
            instance.mask = 0xff;
            instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            instance.accelerationStructureReference = blas.address();
            EX_TRY(temp->instance.init(vk, sizeof(instance), input, &instance));
            VkAccelerationStructureGeometryKHR instances{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            instances.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
            instances.geometry.instances.sType =
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
            instances.geometry.instances.data.deviceAddress = temp->instance.address();
            temp->top.append(instances, 1);
            EX_TRY(temp->top.prepare(vk, top, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                     VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR));

            VkDeviceSize alignment = limits(vk.physicalDevice).minAccelerationStructureScratchOffsetAlignment;
            if (temp->clusters)
                alignment = std::max(alignment, temp->clusters->scratchAlignment);
            const auto size = std::max(temp->bottom.scratchSize, temp->top.scratchSize);
            if (size)
                EX_TRY(temp->scratch.init(vk, size, alignment));
            temp->bottom.info.scratchData.deviceAddress = temp->top.info.scratchData.deviceAddress =
                temp->scratch.address();
            return {};
        }

        Status prepareCopy(uint32_t frame)
        {
            VkDeviceSize size{};
            bool ready{};
            EX_ASSIGN(ready, sizeQuery.read(0, {&size, 1}));
            if (!ready)
                return fail(ErrorKind::Unsupported, "BLAS compact size not ready", VK_NOT_READY);
            temp = std::make_unique<Temporary>();
            temp->frame = frame;
            EX_ASSIGN(temp->destination, bottom.compactDestination(vk, size));
            return prepareTop(temp->destination);
        }

      public:
        static constexpr VkBufferUsageFlags input =
            addressable | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        TextureTable table;
        Buffer offsets;
        enum class Completion
        {
            None,
            Build,
            Compact
        };
        VkDeviceSize bytes{}, savedBytes{}, scratchBytes{};
        std::optional<double> compactMs, buildMs;
        ShadowAlpha alpha{};
        uint32_t opaqueGroups{}, opaqueTriangles{};
        uint32_t clusterCount{};
        VkDeviceSize clusterBytes{}, clusterPayload{};

        static bool supported(VkPhysicalDevice gpu, std::span<const Part> groups, const RayLod& lod,
                              const Buffer& vertices, const Buffer& indices, uint32_t stride,
                              const VkPhysicalDeviceLimits& props, bool useHeaps)
        {
            const auto caps = limits(gpu);
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_R32G32B32_SFLOAT, &format);
            return (format.bufferFeatures & VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR) &&
                   !groups.empty() && groups.size() <= capacity && lod.ranges.size() <= caps.maxGeometryCount &&
                   lod.ranges.size() <= props.maxStorageBufferRange / sizeof(glm::uvec2) &&
                   lod.triangles <= caps.maxPrimitiveCount && caps.maxInstanceCount &&
                   vertices.size() <= props.maxStorageBufferRange &&
                   indices.size() <= props.maxStorageBufferRange &&
                   (stride != 16 ||
                    (vertices.size() / stride + 127) / 128 <= props.maxComputeWorkGroupCount[0]) &&
                   (useHeaps || (caps.maxPerStageDescriptorAccelerationStructures &&
                                 caps.maxDescriptorSetAccelerationStructures &&
                                 TextureTable::supported(gpu, capacity + 1)));
        }

        explicit RayScene(const VulkanDeviceInfo& info) : vk(info), device(info.device) {}

        ~RayScene()
        {
            table.destroy(device);
        }

        Status init(VkDescriptorSetLayout base, VkSampler sampler, std::span<const Part> groups,
                      std::span<const Material> materials, std::span<const RayRange> ranges,
                      const Buffer& vertices, const Buffer& indices,
                      uint32_t stride, uint32_t frame, const RayBuildOptions& options, DescriptorHeaps* heaps)
        {
            const auto& memory = vk.memory;
            if (!vk.dispatch.acceleration)
                return fail(ErrorKind::Initialization, "Bistro acceleration structure functions unavailable");

            if (!options.clusters && options.compactBlas)
            {
                const auto status = vk.dispatch.acceleration.canCompact()
                                        ? sizeQuery.initialize(device, compactSize, 1)
                                        : checkResult(VK_ERROR_FEATURE_NOT_PRESENT, "BLAS size query");
                if (!status)
                {
                    if (status.error().result == VK_ERROR_DEVICE_LOST)
                        return status;
                    std::printf("Bistro BLAS compaction skipped | size query unavailable (%d)\n",
                                int(status.error().result));
                }
            }
            temp = std::make_unique<Temporary>();
            temp->frame = frame;
            if (!options.clusters && options.opacity)
            {
                opacity = std::make_unique<OpacityMicromap>(vk);
                EX_TRY(opacity->init(groups, materials, ranges));
            }
            // OMM classifies individual microtriangles. Never override this classification
            // with whole-geometry flags or discard its unknown candidates.
            alpha = opacity ? ShadowAlpha::Alpha : options.alpha;
            std::vector<Texture*> textures;
            std::vector<uint8_t> opaque;
            for (const auto& group : groups)
            {
                const auto& material = materials[group.material];
                textures.push_back(material.albedo);
                opaque.push_back(alpha != ShadowAlpha::Alpha && material.opaqueAlbedo);
                opaqueGroups += opaque.back();
            }
            for (const auto& range : ranges)
                if (opaque[range.group])
                    opaqueTriangles += range.count / 3;
            const auto flags = options.bottomFlags(bool(sizeQuery));
            if (options.clusters)
            {
                temp->clusters = std::make_unique<ClusterBuild>();
                auto& plan = *temp->clusters;
                plan.pack = options.packClusters;
                EX_TRY(plan.init(vk, *options.clusters, opaque, flags,
                                 clas, temp->positions));
                EX_TRY(bottom.init(vk, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, plan.bottomSize));
                EX_TRY(plan.bindBottom(device, memory, bottom.storageAddress()));
                temp->bottom.scratchSize = plan.scratchSize;
                clusterCount = plan.count;
                clusterBytes = clas.allocationBytes();
            }
            else
            {
                VkAccelerationStructureGeometryKHR geometry{
                    VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
                geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
                auto& triangles = geometry.geometry.triangles;
                triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
                triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
                triangles.vertexStride = stride;
                triangles.maxVertex = uint32_t(vertices.size() / stride - 1);
                triangles.indexType = VK_INDEX_TYPE_UINT32;
                if (stride == 16)
                    EX_TRY(temp->positions.init(device, memory, vertices.size(),
                                                input | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, nullptr,
                                                BufferMemory::DeviceLocal));
                triangles.vertexData.deviceAddress =
                    stride == 16 ? temp->positions.address() : vertices.address();
                const auto indexBase = indices.address();
                std::vector<glm::uvec2> starts;
                for (const auto& range : ranges)
                {
                    // Unknown microtriangles still use the same exact alpha test as the baseline.
                    geometry.flags = opaque[range.group] ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0;
                    triangles.pNext = opacity ? opacity->link(starts.size()) : nullptr;
                    triangles.indexData.deviceAddress = indexBase + sizeof(uint32_t) * range.first;
                    temp->bottom.append(geometry, range.count / 3);
                    starts.emplace_back(range.first, range.group);
                }
                EX_TRY(offsets.init(device, memory, starts.size() * sizeof(glm::uvec2),
                                    addressable | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, starts.data()));
                EX_TRY(temp->bottom.prepare(vk, bottom, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, flags));
            }
            EX_TRY(prepareTop(bottom));
            scratchBytes = std::max(temp->bottom.scratchSize, temp->top.scratchSize);
            bytes = bottom.allocationBytes() + top.allocationBytes() + clusterBytes;
            std::printf("Bistro ray scene | %zu geometries | %s %.2f MiB | temporary %.2f MiB\n",
                        clusterCount ? groups.size() : ranges.size(),
                        clusterCount ? "CLAS + CBLAS + TLAS" : "BLAS + TLAS",
                        double(bytes) / 1048576.,
                        double(temp->positions.size() + temp->scratch.size() +
                               (temp->clusters ? temp->clusters->temporaryBytes() : 0)) /
                            1048576.);
            if (heaps)
                return heaps->table(textures, top.address());
            return table.init(device, base, {VK_SHADER_STAGE_ALL, 0, sizeof(Push)}, sampler, textures,
                              capacity, top.handle());
        }

        // Never report a partial startup time when a timestamp was unavailable.
        std::optional<double> setupMs() const
        {
            if (!buildMs || (opacity && !opacity->bakeMs) || (savedBytes && !compactMs))
                return std::nullopt;
            return *buildMs + (opacity ? *opacity->bakeMs : 0.) + (savedBytes ? *compactMs : 0.);
        }

        VkDeviceSize residentBytes() const
        {
            return bytes + (opacity ? opacity->residentBytes() : 0);
        }

        ClusterBuild* clusterBuild()
        {
            return temp->clusters.get();
        }

        Buffer& positions()
        {
            return temp->positions;
        }

        template <class Barrier> Status record(VkCommandBuffer cmd, Barrier barrier)
        {
            const RayTracingEncoder encoder(cmd, vk.dispatch);
            barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, stage,
                    VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | read | write);
            if (temp->clusters)
                EX_TRY(temp->clusters->record(encoder, temp->bottom.info.scratchData.deviceAddress, barrier));
            else
                EX_TRY(encoder.build(temp->bottom.info, temp->bottom.ranges()));
            // The TLAS and the size query both read the BLAS. The TLAS also reuses scratch.
            barrier(stage, read | write, stage, read | write);
            if (sizeQuery)
                EX_TRY(encoder.compactSize(sizeQuery, bottom.handle()));
            EX_TRY(encoder.build(temp->top.info, temp->top.ranges()));
            barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
            return {};
        }

        // Called during warmup after the original build fence. Cluster moves reuse the build
        // scratch, while triangle copies only keep the compact size query from the first build.
        template <class Barrier>
        Result<bool> compact(VkCommandBuffer cmd, uint32_t frame, Barrier barrier)
        {
            const RayTracingEncoder encoder(cmd, vk.dispatch);
            if (temp && temp->clusters && temp->clusters->ready)
            {
                auto& plan = *temp->clusters;
                auto prepared = plan.prepareMove(vk, clusterBytes);
                if (!prepared)
                {
                    temp.reset();
                    if (prepared.error().result == VK_ERROR_DEVICE_LOST)
                        return std::unexpected(prepared.error());
                    std::printf("Bistro CLAS move skipped | %s\n", prepared.error().message.c_str());
                    return false;
                }
                plan.ready = false;
                temp->frame = frame;
                // Wait for earlier rays before rewriting the cluster BLAS and TLAS in place.
                barrier(stage | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read | write, stage,
                        read | write | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT);
                EX_TRY(plan.record(encoder, temp->top.info.scratchData.deviceAddress, barrier));
                barrier(stage, read | write, stage, read | write);
                EX_TRY(encoder.build(temp->top.info, temp->top.ranges()));
                barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
                return true;
            }
            if (!sizeQuery || temp)
                return false;
            auto ready = prepareCopy(frame);
            sizeQuery.shutdown();
            if (!ready)
            {
                temp.reset();
                if (ready.error().result == VK_ERROR_DEVICE_LOST)
                    return std::unexpected(ready.error());
                std::printf("Bistro BLAS compaction skipped | %s (%d)\n", ready.error().message.c_str(),
                            int(ready.error().result));
                return false;
            }

            // Prior frames on this queue can still trace the original TLAS.
            barrier(stage | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read | write, stage, read | write);
            EX_TRY(encoder.compact(bottom.handle(), temp->destination.handle()));
            barrier(stage, write, stage, read | write);
            EX_TRY(encoder.build(temp->top.info, temp->top.ranges()));
            barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
            return true;
        }

        Completion complete(uint32_t frame)
        {
            if (!temp || frame != temp->frame)
                return Completion::None;
            if (auto& next = temp->destination; next)
            {
                // All earlier users of the old address have finished by this fence.
                savedBytes = bottom.allocationBytes() - next.allocationBytes();
                bytes -= savedBytes;
                std::printf("Bistro BLAS compacted | %.2f -> %.2f MiB | saved %.2f MiB\n",
                            double(bottom.allocationBytes()) / 1048576., double(next.allocationBytes()) / 1048576.,
                            double(savedBytes) / 1048576.);
                bottom = std::move(next);
                temp.reset();
                return Completion::Compact;
            }
            if (opacity)
                opacity->complete();
            if (temp->clusters)
            {
                auto& plan = *temp->clusters;
                if (plan.packedBytes)
                {
                    savedBytes = clusterBytes - plan.packedBytes;
                    bytes -= savedBytes;
                    clusterBytes = plan.packedBytes;
                    clas.swap(plan.packed);
                    std::printf("Bistro CLAS moved | %.2f MiB | saved %.2f MiB\n",
                                double(clusterBytes) / 1048576., double(savedBytes) / 1048576.);
                    temp.reset();
                    return Completion::Compact;
                }
                clusterPayload = plan.payloadBytes();
                std::printf("Bistro CLAS built | %u clusters | payload %.2f MiB | allocated %.2f MiB | CBLAS "
                            "%.2f MiB\n",
                            clusterCount, double(clusterPayload) / 1048576., double(clusterBytes) / 1048576.,
                            double(bottom.allocationBytes()) / 1048576.);
                if (plan.pack)
                {
                    plan.ready = true;
                    temp->frame.reset();
                    return Completion::Build;
                }
            }
            temp.reset();
            return Completion::Build;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
