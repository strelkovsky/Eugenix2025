#pragma once

#include "OpacityMicromap.h"
#include "ClusterBuild.h"
#include "RayBuild.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One static BLAS for the whole street, independent of camera culling and draw submission.
    class RayScene
    {
        static constexpr uint32_t capacity = 256; // BistroRay.comp
        static constexpr VkBufferUsageFlags addressable = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        struct Structure
        {
            Buffer storage;
            VkAccelerationStructureKHR handle{};
            VkDeviceSize allocation{};
        };
        struct Build
        {
            VkAccelerationStructureBuildGeometryInfoKHR info{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
            std::vector<VkAccelerationStructureGeometryKHR> geometry;
            std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges;
            VkDeviceSize scratchSize{};

            void append(const VkAccelerationStructureGeometryKHR& entry, uint32_t primitives)
            {
                geometry.push_back(entry);
                ranges.push_back({primitives, 0, 0, 0});
            }
        };
        struct Temporary
        {
            Buffer positions, instance, scratch;
            std::unique_ptr<ClusterBuild> clusters;
            Build bottom, top;
            Structure destination; // Only populated during the compact copy.
            uint32_t frame{};
        };

        VkDevice device{};
        Structure bottom, top;
        Buffer clas;
        std::unique_ptr<Temporary> temp;
        PFN_vkCreateAccelerationStructureKHR create{};
        PFN_vkDestroyAccelerationStructureKHR destroy{};
        PFN_vkGetAccelerationStructureBuildSizesKHR getSizes{};
        PFN_vkGetAccelerationStructureDeviceAddressKHR getAddress{};
        PFN_vkCmdBuildAccelerationStructuresKHR build{};
        PFN_vkCmdWriteAccelerationStructuresPropertiesKHR writeSize{};
        PFN_vkCmdCopyAccelerationStructureKHR copy{};
        VkQueryPool sizeQuery{};

        static constexpr auto stage = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
        static constexpr auto read = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
        static constexpr auto write = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        static constexpr auto compactSize = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;

        Result<> allocate(Build& plan, Structure& target, VkAccelerationStructureTypeKHR type,
                          const VkPhysicalDeviceMemoryProperties& memory)
        {
            auto& info = plan.info;
            info.type = type;
            // The one-instance TLAS keeps its original hint, including after a compact copy.
            if (type == VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR)
                info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
            info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
            info.geometryCount = uint32_t(plan.geometry.size());
            info.pGeometries = plan.geometry.data();
            std::vector<uint32_t> counts;
            for (const auto& range : plan.ranges)
                counts.push_back(range.primitiveCount);
            VkAccelerationStructureBuildSizesInfoKHR sizes{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
            getSizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts.data(), &sizes);
            plan.scratchSize = sizes.buildScratchSize;
            if (!target.handle)
                EX_TRY(createStorage(target, type, sizes.accelerationStructureSize, memory));
            info.dstAccelerationStructure = target.handle;
            return {};
        }

        Result<> createStorage(Structure& target, VkAccelerationStructureTypeKHR type, VkDeviceSize size,
                               const VkPhysicalDeviceMemoryProperties& memory)
        {
            EX_TRY(target.storage.init(device, memory, size,
                                       addressable | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR,
                                       nullptr, BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, target.storage.handle(), &requirements);
            target.allocation = requirements.size;
            VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
            ci.type = type;
            ci.buffer = target.storage.handle();
            ci.size = size;
            EX_TRY(checkResult(create(device, &ci, nullptr, &target.handle),
                               "vkCreateAccelerationStructureKHR"));
            return {};
        }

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
        Result<> prepareTop(VkAccelerationStructureKHR blas, VkPhysicalDevice gpu,
                            const VkPhysicalDeviceMemoryProperties& memory)
        {
            VkAccelerationStructureDeviceAddressInfoKHR address{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
            address.accelerationStructure = blas;
            VkAccelerationStructureInstanceKHR instance{};
            for (int i = 0; i < 3; ++i)
                instance.transform.matrix[i][i] = 1.f;
            instance.mask = 0xff;
            instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            instance.accelerationStructureReference = getAddress(device, &address);
            EX_TRY(temp->instance.init(device, memory, sizeof(instance), input, &instance));
            VkAccelerationStructureGeometryKHR instances{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            instances.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
            instances.geometry.instances.sType =
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
            instances.geometry.instances.data.deviceAddress = temp->instance.address();
            temp->top.append(instances, 1);
            EX_TRY(allocate(temp->top, top, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, memory));

            VkDeviceSize align = limits(gpu).minAccelerationStructureScratchOffsetAlignment;
            if (temp->clusters)
                align = std::max(align, temp->clusters->scratchAlignment);
            const auto size = std::max(temp->bottom.scratchSize, temp->top.scratchSize);
            EX_TRY(temp->scratch.init(device, memory, size + align - 1,
                                      addressable | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, nullptr,
                                      BufferMemory::DeviceLocal));
            const auto scratch = (temp->scratch.address() + align - 1) & ~(align - 1);
            temp->bottom.info.scratchData.deviceAddress = temp->top.info.scratchData.deviceAddress = scratch;
            return {};
        }

        void recordBuild(VkCommandBuffer cmd, Build& plan)
        {
            const auto* ranges = plan.ranges.data();
            build(cmd, 1, &plan.info, &ranges);
        }

        Result<> prepareCopy(VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                             uint32_t frame)
        {
            VkDeviceSize size{};
            EX_TRY(checkResult(vkGetQueryPoolResults(device, sizeQuery, 0, 1, sizeof(size), &size,
                                                     sizeof(size), VK_QUERY_RESULT_64_BIT),
                               "BLAS compact size"));
            if (!size || size >= bottom.storage.size())
                return fail(ErrorKind::Unsupported, "no size reduction");

            temp = std::make_unique<Temporary>();
            temp->frame = frame;
            EX_TRY(createStorage(temp->destination, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, size,
                                 memory));
            if (temp->destination.allocation >= bottom.allocation)
                return fail(ErrorKind::Unsupported, "no allocation reduction");
            return prepareTop(temp->destination.handle, gpu, memory);
        }

      public:
        static constexpr VkBufferUsageFlags input =
            addressable | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        std::unique_ptr<OpacityMicromap> opacity;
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

        ~RayScene()
        {
            if (!device)
                return;
            table.destroy(device);
            if (top.handle)
                destroy(device, top.handle, nullptr);
            if (bottom.handle)
                destroy(device, bottom.handle, nullptr);
            if (temp && temp->destination.handle)
                destroy(device, temp->destination.handle, nullptr);
            vkDestroyQueryPool(device, sizeQuery, nullptr);
        }

        Result<> init(VkDevice logical, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      VkDescriptorSetLayout base, VkSampler sampler, std::span<const Part> groups,
                      std::span<const Material> materials, std::span<const RayRange> ranges,
                      const Buffer& vertices, const Buffer& indices,
                      uint32_t stride, uint32_t frame, const RayBuildOptions& options, DescriptorHeaps* heaps)
        {
            device = logical;
            create = reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device, "vkCreateAccelerationStructureKHR"));
            destroy = reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device, "vkDestroyAccelerationStructureKHR"));
            getSizes = reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>(
                vkGetDeviceProcAddr(device, "vkGetAccelerationStructureBuildSizesKHR"));
            getAddress = reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>(
                vkGetDeviceProcAddr(device, "vkGetAccelerationStructureDeviceAddressKHR"));
            build = reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>(
                vkGetDeviceProcAddr(device, "vkCmdBuildAccelerationStructuresKHR"));
            if (!create || !destroy || !getSizes || !getAddress || !build)
                return fail(ErrorKind::Initialization, "Bistro acceleration structure functions unavailable");

            if (!options.clusters && options.compactBlas)
            {
                writeSize = reinterpret_cast<PFN_vkCmdWriteAccelerationStructuresPropertiesKHR>(
                    vkGetDeviceProcAddr(device, "vkCmdWriteAccelerationStructuresPropertiesKHR"));
                copy = reinterpret_cast<PFN_vkCmdCopyAccelerationStructureKHR>(
                    vkGetDeviceProcAddr(device, "vkCmdCopyAccelerationStructureKHR"));
                VkQueryPoolCreateInfo pool{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
                pool.queryType = compactSize;
                pool.queryCount = 1;
                VkQueryPool query{};
                const auto status = writeSize && copy ? vkCreateQueryPool(device, &pool, nullptr, &query)
                                                      : VK_ERROR_FEATURE_NOT_PRESENT;
                if (status == VK_ERROR_DEVICE_LOST)
                    return checkResult(status, "BLAS size query");
                if (status == VK_SUCCESS)
                    sizeQuery = query;
                else
                    std::printf("Bistro BLAS compaction skipped | size query unavailable (%d)\n",
                                int(status));
            }
            temp = std::make_unique<Temporary>();
            temp->frame = frame;
            if (!options.clusters && options.opacity)
            {
                opacity = std::make_unique<OpacityMicromap>();
                EX_TRY(opacity->init(device, gpu, memory, groups, materials, ranges));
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
            const auto flags = options.bottomFlags(sizeQuery != VK_NULL_HANDLE);
            if (options.clusters)
            {
                temp->clusters = std::make_unique<ClusterBuild>();
                auto& plan = *temp->clusters;
                plan.pack = options.packClusters;
                EX_TRY(plan.init(device, gpu, memory, *options.clusters, opaque, flags,
                                 clas, temp->positions));
                EX_TRY(createStorage(bottom, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, plan.bottomSize,
                                     memory));
                EX_TRY(plan.bindBottom(device, memory, bottom.storage.address()));
                temp->bottom.scratchSize = plan.scratchSize;
                clusterCount = plan.count;
                VkMemoryRequirements requirements{};
                vkGetBufferMemoryRequirements(device, clas.handle(), &requirements);
                clusterBytes = requirements.size;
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
                temp->bottom.info.flags = flags;
                EX_TRY(
                    allocate(temp->bottom, bottom, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, memory));
            }
            EX_TRY(prepareTop(bottom.handle, gpu, memory));
            scratchBytes = std::max(temp->bottom.scratchSize, temp->top.scratchSize);
            bytes = bottom.allocation + top.allocation + clusterBytes;
            std::printf("Bistro ray scene | %zu geometries | %s %.2f MiB | temporary %.2f MiB\n",
                        clusterCount ? groups.size() : ranges.size(),
                        clusterCount ? "CLAS + CBLAS + TLAS" : "BLAS + TLAS",
                        double(bytes) / 1048576.,
                        double(temp->positions.size() + temp->scratch.size() +
                               (temp->clusters ? temp->clusters->temporaryBytes() : 0)) /
                            1048576.);
            if (heaps)
            {
                VkAccelerationStructureDeviceAddressInfoKHR address{
                    VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
                address.accelerationStructure = top.handle;
                const auto tlas = getAddress(device, &address);
                if (!tlas)
                    return fail(ErrorKind::InvalidState, "No TLAS address for descriptor heap");
                return heaps->table(textures, tlas);
            }
            return table.init(device, base, {VK_SHADER_STAGE_ALL, 0, sizeof(Push)}, sampler, textures,
                              capacity, top.handle);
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

        template <class Barrier> void record(VkCommandBuffer cmd, Barrier barrier)
        {
            barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, stage,
                    VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | read | write);
            if (temp->clusters)
                temp->clusters->record(cmd, temp->bottom.info.scratchData.deviceAddress, barrier);
            else
                recordBuild(cmd, temp->bottom);
            // The TLAS and the size query both read the BLAS. The TLAS also reuses scratch.
            barrier(stage, read | write, stage, read | write);
            if (sizeQuery)
            {
                vkCmdResetQueryPool(cmd, sizeQuery, 0, 1);
                writeSize(cmd, 1, &bottom.handle, compactSize, sizeQuery, 0);
            }
            recordBuild(cmd, temp->top);
            barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
        }

        // Called during warmup after the original build fence. Cluster moves reuse the build
        // scratch, while triangle copies only keep the compact size query from the first build.
        template <class Barrier>
        Result<bool> compact(VkCommandBuffer cmd, VkPhysicalDevice gpu,
                             const VkPhysicalDeviceMemoryProperties& memory, uint32_t frame, Barrier barrier)
        {
            if (temp && temp->clusters && temp->clusters->ready)
            {
                auto& plan = *temp->clusters;
                auto prepared = plan.prepareMove(device, memory, clusterBytes);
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
                plan.record(cmd, temp->top.info.scratchData.deviceAddress, barrier);
                barrier(stage, read | write, stage, read | write);
                recordBuild(cmd, temp->top);
                barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
                return true;
            }
            if (!sizeQuery || temp)
                return false;
            auto ready = prepareCopy(gpu, memory, frame);
            vkDestroyQueryPool(device, sizeQuery, nullptr);
            sizeQuery = {};
            if (!ready)
            {
                if (temp && temp->destination.handle)
                    destroy(device, temp->destination.handle, nullptr);
                temp.reset();
                if (ready.error().result == VK_ERROR_DEVICE_LOST)
                    return std::unexpected(ready.error());
                std::printf("Bistro BLAS compaction skipped | %s (%d)\n", ready.error().message.c_str(),
                            int(ready.error().result));
                return false;
            }

            // Prior frames on this queue can still trace the original TLAS.
            barrier(stage | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read | write, stage, read | write);
            VkCopyAccelerationStructureInfoKHR info{VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR};
            info.src = bottom.handle;
            info.dst = temp->destination.handle;
            info.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
            copy(cmd, &info);
            barrier(stage, write, stage, read | write);
            recordBuild(cmd, temp->top);
            barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
            return true;
        }

        Completion complete(uint32_t frame)
        {
            if (!temp || frame != temp->frame)
                return Completion::None;
            if (auto& next = temp->destination; next.handle)
            {
                // All earlier users of the old address have finished by this fence.
                savedBytes = bottom.allocation - next.allocation;
                bytes -= savedBytes;
                std::printf("Bistro BLAS compacted | %.2f -> %.2f MiB | saved %.2f MiB\n",
                            double(bottom.allocation) / 1048576., double(next.allocation) / 1048576.,
                            double(savedBytes) / 1048576.);
                destroy(device, bottom.handle, nullptr);
                bottom.handle = next.handle;
                bottom.storage.swap(next.storage);
                bottom.allocation = next.allocation;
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
                            double(bottom.allocation) / 1048576.);
                if (plan.pack)
                {
                    plan.ready = true;
                    temp->frame = UINT32_MAX;
                    return Completion::Build;
                }
            }
            temp.reset();
            return Completion::Build;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
