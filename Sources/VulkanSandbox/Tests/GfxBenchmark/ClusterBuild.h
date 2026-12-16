#pragma once

#include "Meshlets.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One CLAS per selected meshlet. A single cluster BLAS references the complete street.
    // The build inputs and address list are only needed until the submission fence.
    class ClusterBuild
    {
        using Triangle = VkClusterAccelerationStructureBuildTriangleClusterInfoNV;
        using Bottom = VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV;
        static constexpr auto address = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        static constexpr auto input =
            address | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        static constexpr auto storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

        VkClusterAccelerationStructureTriangleClusterInputNV triangles{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_TRIANGLE_CLUSTER_INPUT_NV};
        VkClusterAccelerationStructureClustersBottomLevelInputNV bottom{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_CLUSTERS_BOTTOM_LEVEL_INPUT_NV};
        VkClusterAccelerationStructureCommandsInfoNV clusters{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV};
        VkClusterAccelerationStructureCommandsInfoNV assemble{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV};
        PFN_vkCmdBuildClusterAccelerationStructureIndirectNV execute{};
        Buffer indices, descriptors, addresses, references, destination, sizes;
        VkClusterAccelerationStructureMoveObjectsInputNV move{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_MOVE_OBJECTS_INPUT_NV};
        VkClusterAccelerationStructureCommandsInfoNV relocate{
            VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV};
        Buffer relocatedAddresses;
        uint32_t bottomAlignment{}, clusterAlignment{};

      public:
        Buffer remap, packed;
        VkDeviceSize packedBytes{};
        bool pack{}, ready{};
        VkDeviceSize bottomSize{}, scratchSize{}, scratchAlignment{};
        uint32_t count{}, vertexCount{};

        Result<> init(VkDevice device, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      const ClusterGeometry& data, std::span<const uint8_t> opaque,
                      VkBuildAccelerationStructureFlagsKHR flags, Buffer& clas, Buffer& positions)
        {
            const auto groups = uint32_t(opaque.size());
            auto getSizes = reinterpret_cast<PFN_vkGetClusterAccelerationStructureBuildSizesNV>(
                vkGetDeviceProcAddr(device, "vkGetClusterAccelerationStructureBuildSizesNV"));
            execute = reinterpret_cast<PFN_vkCmdBuildClusterAccelerationStructureIndirectNV>(
                vkGetDeviceProcAddr(device, "vkCmdBuildClusterAccelerationStructureIndirectNV"));
            if (!getSizes || !execute)
                return fail(ErrorKind::Unsupported, "Missing CLAS commands");

            VkPhysicalDeviceClusterAccelerationStructurePropertiesNV caps{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_PROPERTIES_NV};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &caps;
            vkGetPhysicalDeviceProperties2(gpu, &props);
            const auto& limits = props.properties.limits;
            if (data.ranges.empty() || data.ranges.size() > UINT32_MAX || !groups ||
                groups - 1 >= caps.maxClusterGeometryIndex ||
                caps.maxVerticesPerCluster < MeshletData::maxVertices ||
                caps.maxTrianglesPerCluster < data.maxTriangles || !caps.clusterByteAlignment ||
                !caps.clusterScratchByteAlignment || !caps.clusterBottomLevelByteAlignment ||
                data.remap.size() > limits.maxStorageBufferRange / 12 ||
                (data.remap.size() + 127) / 128 > limits.maxComputeWorkGroupCount[0])
                return fail(ErrorKind::Unsupported, "CLAS device or meshlet limits");

            count = uint32_t(data.ranges.size());
            vertexCount = uint32_t(data.remap.size());
            triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            triangles.maxGeometryIndexValue = groups - 1;
            triangles.maxClusterUniqueGeometryCount = 1;
            triangles.maxClusterTriangleCount = data.maxTriangles;
            triangles.maxClusterVertexCount = MeshletData::maxVertices;
            triangles.maxTotalTriangleCount = uint32_t(data.indices.size() / 3);
            triangles.maxTotalVertexCount = vertexCount;
            auto& first = clusters.input;
            first.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
            first.flags = flags;
            first.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_TRIANGLE_CLUSTER_NV;
            first.opMode = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV;
            first.maxAccelerationStructureCount = count;
            first.opInput.pTriangleClusters = &triangles;

            bottom.maxTotalClusterCount = bottom.maxClusterCountPerAccelerationStructure = count;
            auto& second = assemble.input;
            second.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
            second.flags = first.flags;
            second.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_CLUSTERS_BOTTOM_LEVEL_NV;
            second.opMode = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_EXPLICIT_DESTINATIONS_NV;
            second.maxAccelerationStructureCount = 1;
            second.opInput.pClustersBottomLevel = &bottom;

            VkAccelerationStructureBuildSizesInfoKHR a{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
            VkAccelerationStructureBuildSizesInfoKHR b{
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
            getSizes(device, &first, &a);
            getSizes(device, &second, &b);
            bottomSize = b.accelerationStructureSize;
            bottomAlignment = caps.clusterBottomLevelByteAlignment;
            clusterAlignment = caps.clusterByteAlignment;
            scratchSize = std::max(a.buildScratchSize, b.buildScratchSize);
            if (pack)
            {
                move.type = VK_CLUSTER_ACCELERATION_STRUCTURE_TYPE_TRIANGLE_CLUSTER_NV;
                move.noMoveOverlap = VK_TRUE;
                move.maxMovedBytes = a.accelerationStructureSize;
                auto& op = relocate.input;
                op.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
                op.maxAccelerationStructureCount = count;
                op.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_MOVE_OBJECTS_NV;
                op.opMode = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV;
                op.opInput.pMoveObjects = &move;
                VkAccelerationStructureBuildSizesInfoKHR moveSizes{
                    VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
                getSizes(device, &op, &moveSizes);
                scratchSize =
                    std::max({scratchSize, moveSizes.buildScratchSize, moveSizes.updateScratchSize});
            }
            scratchAlignment = caps.clusterScratchByteAlignment;
            if (!a.accelerationStructureSize || !bottomSize)
                return fail(ErrorKind::Unsupported, "Invalid CLAS build sizes");

            constexpr auto local = BufferMemory::DeviceLocal;
            const VkDeviceSize mask = caps.clusterByteAlignment - 1;
            EX_TRY(clas.init(device, memory, a.accelerationStructureSize + mask,
                             address | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, nullptr,
                             local));
            EX_TRY(positions.init(device, memory, VkDeviceSize(vertexCount) * 12, input | storage, nullptr,
                                  local));
            EX_TRY(remap.init(device, memory, data.remap.size() * sizeof(uint32_t), address | storage,
                              data.remap.data()));
            EX_TRY(indices.init(device, memory, data.indices.size(), input, data.indices.data()));
            EX_TRY(descriptors.init(device, memory, sizeof(Triangle) * count, input));
            auto entries = descriptors.mapped<Triangle>();
            if (!entries)
                return std::unexpected(entries.error());
            const auto ib = indices.address(), vb = positions.address();
            VkDeviceSize base = 0, indexBase = 0;
            for (size_t i = 0; i < count; ++i)
            {
                const auto& range = data.ranges[i];
                auto& item = (*entries)[i];
                item = {};
                // Both builders store triangles in the order used for UV lookup in the cooked index buffer.
                item.clusterID = range.first;
                item.baseGeometryIndexAndGeometryFlags.geometryIndex = range.group;
                if (opaque[range.group])
                    item.baseGeometryIndexAndGeometryFlags.geometryFlags =
                        VK_CLUSTER_ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT_NV;
                item.triangleCount = range.triangleCount;
                item.vertexCount = range.vertexCount;
                item.indexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_8BIT_NV;
                item.vertexBufferStride = 12;
                item.indexBuffer = ib + indexBase;
                indexBase += 3 * range.triangleCount;
                item.vertexBuffer = vb + base * 12;
                base += range.vertexCount;
            }

            EX_TRY(addresses.init(device, memory, sizeof(VkDeviceAddress) * count, input | storage, nullptr,
                                  local));
            EX_TRY(sizes.init(device, memory, sizeof(uint32_t) * count, address | storage));
            clusters.dstImplicitData = (clas.address() + mask) & ~mask;
            clusters.dstAddressesArray = {addresses.address(), sizeof(VkDeviceAddress), addresses.size()};
            clusters.dstSizesArray = {sizes.address(), sizeof(uint32_t), sizes.size()};
            clusters.srcInfosArray = {descriptors.address(), sizeof(Triangle), descriptors.size()};
            const Bottom list{count, sizeof(VkDeviceAddress), addresses.address()};
            EX_TRY(references.init(device, memory, sizeof(list), input, &list));
            assemble.srcInfosArray = {references.address(), sizeof(list), sizeof(list)};
            return {};
        }

        Result<> bindBottom(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory,
                            VkDeviceAddress target)
        {
            if (target % bottomAlignment)
                return fail(ErrorKind::Unsupported, "Unaligned cluster BLAS");
            EX_TRY(destination.init(device, memory, sizeof(target), input | storage, &target));
            assemble.dstAddressesArray = {destination.address(), sizeof(target), sizeof(target)};
            assemble.dstSizesArray.stride = sizeof(uint32_t);
            return {};
        }

        VkDeviceSize temporaryBytes() const
        {
            return remap.size() + indices.size() + descriptors.size() + addresses.size() + sizes.size() +
                   references.size() + destination.size();
        }

        VkDeviceSize payloadBytes()
        {
            VkDeviceSize bytes = 0;
            if (const auto values = sizes.mapped<uint32_t>())
                for (auto size : *values)
                    bytes += size;
            return bytes;
        }

        // The build fence makes the per-cluster sizes available on the host. A move
        // needs only their aligned sum, not the conservative initial build bound.
        Result<> prepareMove(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory,
                             VkDeviceSize original)
        {
            const VkDeviceSize mask = clusterAlignment - 1;
            auto values = sizes.mapped<uint32_t>();
            if (!values)
                return std::unexpected(values.error());
            VkDeviceSize total = 0;
            for (auto size : *values)
            {
                if (!size)
                    return fail(ErrorKind::InvalidState, "Empty CLAS");
                total += (size + mask) & ~mask;
            }
            if (total + mask >= original)
                return fail(ErrorKind::Unsupported, "No CLAS size reduction");

            EX_TRY(packed.init(device, memory, total + mask,
                               address | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, nullptr,
                               BufferMemory::DeviceLocal));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, packed.handle(), &requirements);
            if (requirements.size >= original)
                return fail(ErrorKind::Unsupported, "No CLAS allocation reduction");
            packedBytes = requirements.size;
            EX_TRY(relocatedAddresses.init(device, memory, addresses.size(), input | storage, nullptr,
                                           BufferMemory::DeviceLocal));
            const Bottom list{count, sizeof(VkDeviceAddress), relocatedAddresses.address()};
            EX_TRY(references.write(&list, sizeof(list)));
            static_assert(sizeof(VkClusterAccelerationStructureMoveObjectsInfoNV) == sizeof(VkDeviceAddress));
            relocate.srcInfosArray = clusters.dstAddressesArray;
            relocate.dstImplicitData = (packed.address() + mask) & ~mask;
            relocate.dstAddressesArray = {list.clusterReferences, sizeof(VkDeviceAddress), addresses.size()};
            relocate.dstSizesArray.stride = sizeof(uint32_t);
            return {};
        }

        template <class Barrier> void record(VkCommandBuffer cmd, VkDeviceAddress scratch, Barrier barrier)
        {
            constexpr auto stage = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
            constexpr auto access = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                                    VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
            auto& operation = packedBytes ? relocate : clusters;
            operation.scratchData = assemble.scratchData = scratch;
            execute(cmd, &operation);
            // The second operation consumes the list of addresses written by the first
            // and reuses the same scratch range.
            barrier(stage, access, stage,
                    access | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            execute(cmd, &assemble);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
