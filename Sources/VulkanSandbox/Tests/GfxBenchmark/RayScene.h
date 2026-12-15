#pragma once

#include "OpacityMicromap.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One static LOD0 BLAS for the whole street, independent of camera culling and draw submission.
    class RayScene
    {
        static constexpr uint32_t capacity = 256; // BistroRay.comp
        static constexpr VkBufferUsageFlags addressable = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        struct Structure
        {
            Buffer storage;
            VkAccelerationStructureKHR handle{};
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
            Build bottom, top;
            uint32_t frame{};
        };

        VkDevice device{};
        Structure bottom, top;
        std::unique_ptr<Temporary> temp;
        PFN_vkCreateAccelerationStructureKHR create{};
        PFN_vkDestroyAccelerationStructureKHR destroy{};
        PFN_vkGetAccelerationStructureBuildSizesKHR getSizes{};
        PFN_vkGetAccelerationStructureDeviceAddressKHR getAddress{};
        PFN_vkCmdBuildAccelerationStructuresKHR build{};

        Result<> allocate(Build& plan, Structure& target, VkAccelerationStructureTypeKHR type,
                          const VkPhysicalDeviceMemoryProperties& memory)
        {
            auto& info = plan.info;
            info.type = type;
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
            EX_TRY(target.storage.init(device, memory, sizes.accelerationStructureSize,
                                       addressable | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR,
                                       nullptr, BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, target.storage.handle(), &requirements);
            bytes += requirements.size;
            VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
            ci.type = type;
            ci.buffer = target.storage.handle();
            ci.size = sizes.accelerationStructureSize;
            EX_TRY(checkResult(create(device, &ci, nullptr, &target.handle),
                               "vkCreateAccelerationStructureKHR"));
            info.dstAccelerationStructure = target.handle;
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

      public:
        static constexpr VkBufferUsageFlags input =
            addressable | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        std::unique_ptr<OpacityMicromap> opacity;
        TextureTable table;
        Buffer offsets;
        VkDeviceSize bytes{};

        static bool supported(VkPhysicalDevice gpu, std::span<const Part> groups, const Buffer& vertices,
                              const Buffer& indices, uint32_t stride, const VkPhysicalDeviceLimits& props)
        {
            const auto caps = limits(gpu);
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_R32G32B32_SFLOAT, &format);
            uint64_t triangles = 0;
            for (const auto& group : groups)
                triangles += group.count / 3;
            return (format.bufferFeatures & VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR) &&
                   !groups.empty() && groups.size() <= capacity && groups.size() <= caps.maxGeometryCount &&
                   triangles <= caps.maxPrimitiveCount && caps.maxInstanceCount &&
                   caps.maxPerStageDescriptorAccelerationStructures &&
                   caps.maxDescriptorSetAccelerationStructures &&
                   vertices.size() <= props.maxStorageBufferRange &&
                   indices.size() <= props.maxStorageBufferRange &&
                   (stride != 16 ||
                    (vertices.size() / stride + 127) / 128 <= props.maxComputeWorkGroupCount[0]) &&
                   TextureTable::supported(gpu, capacity + 1);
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
        }

        Result<> init(VkDevice logical, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      VkDescriptorSetLayout base, VkSampler sampler, std::span<const Part> groups,
                      std::span<const Material> materials, const Buffer& vertices, const Buffer& indices,
                      uint32_t stride, uint32_t frame, bool enableOpacity)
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

            temp = std::make_unique<Temporary>();
            temp->frame = frame;
            if (enableOpacity)
            {
                opacity = std::make_unique<OpacityMicromap>();
                EX_TRY(opacity->init(device, gpu, memory, groups, materials));
            }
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
            std::vector<Texture*> textures;
            std::vector<uint32_t> starts;
            for (const auto& group : groups)
            {
                // Unknown microtriangles still use the same exact alpha test as the baseline.
                triangles.pNext = opacity ? opacity->link(textures.size()) : nullptr;
                triangles.indexData.deviceAddress = indexBase + sizeof(uint32_t) * group.first;
                temp->bottom.append(geometry, group.count / 3);
                starts.push_back(group.first);
                textures.push_back(materials[group.material].albedo);
            }
            EX_TRY(offsets.init(device, memory, starts.size() * sizeof(uint32_t),
                                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, starts.data()));
            EX_TRY(allocate(temp->bottom, bottom, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, memory));

            VkAccelerationStructureDeviceAddressInfoKHR address{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
            address.accelerationStructure = bottom.handle;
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

            const VkDeviceSize align = limits(gpu).minAccelerationStructureScratchOffsetAlignment;
            const auto size = std::max(temp->bottom.scratchSize, temp->top.scratchSize);
            EX_TRY(temp->scratch.init(device, memory, size + align - 1,
                                      addressable | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, nullptr,
                                      BufferMemory::DeviceLocal));
            const auto scratch = (temp->scratch.address() + align - 1) & ~(align - 1);
            temp->bottom.info.scratchData.deviceAddress = temp->top.info.scratchData.deviceAddress = scratch;
            std::printf("Bistro ray scene | %zu geometries | BLAS + TLAS %.2f MiB | temporary %.2f MiB\n",
                        groups.size(), double(bytes) / 1048576.,
                        double(temp->positions.size() + temp->scratch.size()) / 1048576.);
            return table.init(device, base, {VK_SHADER_STAGE_ALL, 0, sizeof(Push)}, sampler, textures,
                              capacity, top.handle);
        }

        VkDeviceSize residentBytes() const
        {
            return bytes + (opacity ? opacity->residentBytes() : 0);
        }

        Buffer& positions()
        {
            return temp->positions;
        }

        template <class Barrier> void record(VkCommandBuffer cmd, Barrier barrier)
        {
            constexpr auto stage = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
            constexpr auto read = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
            constexpr auto write = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
            const auto recordBuild = [&](Build& plan)
            {
                const auto* ranges = plan.ranges.data();
                build(cmd, 1, &plan.info, &ranges);
            };
            barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, stage,
                    VK_ACCESS_2_SHADER_READ_BIT | read | write);
            recordBuild(temp->bottom);
            // The TLAS reads the BLAS and reuses the same scratch allocation.
            barrier(stage, read | write, stage, read | write);
            recordBuild(temp->top);
            barrier(stage, write, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, read);
        }

        OpacityMicromap* complete(uint32_t frame)
        {
            if (temp && frame == temp->frame)
            {
                if (opacity)
                    opacity->complete();
                temp.reset();
                return opacity.get();
            }
            return nullptr;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
