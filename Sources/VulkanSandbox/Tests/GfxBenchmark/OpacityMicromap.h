#pragma once

#include "RayLod.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One four-state level-2 micromap for the selected ray ranges. The bake reads
    // the same GPU vertex stream and albedo mip as the ray query candidate shader.
    class OpacityMicromap
    {
        static constexpr auto format = VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT;
        static constexpr uint32_t level = 2;
        static constexpr uint32_t headerBytes = (2 + 256) * sizeof(uint32_t);
        static_assert(sizeof(VkMicromapTriangleEXT) == 8 && format == 2 &&
                      offsetof(Push, params) == 80 && offsetof(Push, mode) == 96);

        struct Temporary
        {
            Buffer input, scratch, coverage, counters;
            VkMicromapBuildInfoEXT info{VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT};
            VkMicromapUsageEXT usage{};
            std::vector<VkMicromapUsageEXT> usages;
            std::vector<VkAccelerationStructureTrianglesOpacityMicromapEXT> links;
            uint32_t descriptorWord{};
        };

        VkDevice device{};
        VkMicromapEXT handle{};
        PFN_vkDestroyMicromapEXT destroy{};
        PFN_vkCmdBuildMicromapsEXT build{};
        std::unique_ptr<Temporary> temp;
        std::unique_ptr<Buffer> storage;
        bool discardable{};
        uint32_t total{};
        VkDeviceSize allocation{};

        void release()
        {
            if (handle)
                destroy(device, handle, nullptr);
            handle = {};
            storage.reset();
        }

      public:
        uint32_t opaque{}, transparent{}, unknown{};
        std::optional<double> bakeMs;
        VkDeviceSize temporaryBytes{};

        ~OpacityMicromap()
        {
            release();
        }

        VkDeviceSize residentBytes() const
        {
            return discardable ? 0 : allocation;
        }

        const auto* link(size_t range) const
        {
            return &temp->links[range];
        }

        Result<> init(VkDevice logical, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      std::span<const Part> groups, std::span<const Material> materials,
                      std::span<const RayRange> ranges)
        {
            device = logical;
            const auto create =
                reinterpret_cast<PFN_vkCreateMicromapEXT>(vkGetDeviceProcAddr(device, "vkCreateMicromapEXT"));
            destroy = reinterpret_cast<PFN_vkDestroyMicromapEXT>(
                vkGetDeviceProcAddr(device, "vkDestroyMicromapEXT"));
            const auto sizesFor = reinterpret_cast<PFN_vkGetMicromapBuildSizesEXT>(
                vkGetDeviceProcAddr(device, "vkGetMicromapBuildSizesEXT"));
            build = reinterpret_cast<PFN_vkCmdBuildMicromapsEXT>(
                vkGetDeviceProcAddr(device, "vkCmdBuildMicromapsEXT"));
            if (!create || !destroy || !sizesFor || !build)
                return fail(ErrorKind::Unsupported, "Missing micromap device commands");

            VkPhysicalDeviceOpacityMicromapPropertiesEXT caps{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_PROPERTIES_EXT};
            VkPhysicalDeviceAccelerationStructurePropertiesKHR acceleration{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &caps;
            caps.pNext = &acceleration;
            vkGetPhysicalDeviceProperties2(gpu, &props);
            const auto& limits = props.properties.limits;
            if (caps.maxOpacity4StateSubdivisionLevel < level || groups.size() > 256)
                return fail(ErrorKind::Unsupported, "OMM format or group limit");

            uint32_t triangles = 0;
            VkDeviceSize tiles = 0;
            for (const auto& range : ranges)
            {
                if ((range.count / 3 + 63) / 64 > limits.maxComputeWorkGroupCount[0])
                    return fail(ErrorKind::Unsupported, "OMM range exceeds dispatch limit");
                triangles += range.count / 3;
                const auto size = materials[groups[range.group].material].albedo->extent;
                tiles = std::max(tiles, VkDeviceSize((size.width + 3) / 4) * ((size.height + 3) / 4));
            }
            // Both addresses in VkMicromapBuildInfoEXT must be 256-byte aligned.
            constexpr VkDeviceSize alignment = 256;
            const auto dataBytes = (4ull * triangles + alignment - 1) & ~(alignment - 1);
            const auto inputBytes = dataBytes + sizeof(VkMicromapTriangleEXT) * triangles;
            const auto coverageBytes = headerBytes + tiles * sizeof(uint32_t);
            if (!triangles || triangles > UINT32_MAX / 16 || inputBytes > limits.maxStorageBufferRange ||
                coverageBytes > limits.maxStorageBufferRange)
                return fail(ErrorKind::Unsupported, "OMM exceeds storage buffer limits");
            total = triangles * 16;
            temp = std::make_unique<Temporary>();
            auto& t = *temp;
            t.descriptorWord = uint32_t(dataBytes / sizeof(uint32_t));
            t.usage = {triangles, level, format};
            auto& info = t.info;
            info.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
            info.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
            info.flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT;
            info.usageCountsCount = 1;
            info.pUsageCounts = &t.usage;
            info.triangleArrayStride = sizeof(VkMicromapTriangleEXT);
            VkMicromapBuildSizesInfoEXT sizes{VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT};
            sizesFor(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &sizes);
            discardable = sizes.discardable != 0;
            constexpr auto address = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
            constexpr auto local = BufferMemory::DeviceLocal;
            storage = std::make_unique<Buffer>();
            EX_TRY(storage->init(device, memory, sizes.micromapSize,
                                 VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT | address, nullptr, local));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, storage->handle(), &requirements);
            allocation = requirements.size;
            VkMicromapCreateInfoEXT ci{VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT};
            ci.type = info.type;
            ci.buffer = storage->handle();
            ci.size = sizes.micromapSize;
            EX_TRY(checkResult(create(device, &ci, nullptr, &handle), "vkCreateMicromapEXT"));
            info.dstMicromap = handle;

            EX_TRY(t.input.init(device, memory, inputBytes,
                                address | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                    VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT,
                                nullptr, local));
            info.data.deviceAddress = t.input.address();
            info.triangleArray.deviceAddress = info.data.deviceAddress + dataBytes;
            if (info.data.deviceAddress % alignment)
                return fail(ErrorKind::Unsupported, "Unaligned micromap input");
            if (sizes.buildScratchSize)
            {
                const VkDeviceSize mask = acceleration.minAccelerationStructureScratchOffsetAlignment - 1;
                EX_TRY(t.scratch.init(device, memory, sizes.buildScratchSize + mask,
                                      address | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, nullptr, local));
                info.scratchData.deviceAddress = (t.scratch.address() + mask) & ~mask;
            }
            EX_TRY(t.coverage.init(device, memory, coverageBytes,
                                   address | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                   nullptr, local));
            EX_TRY(t.counters.init(device, memory, 2 * sizeof(uint32_t), VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            temporaryBytes = inputBytes + coverageBytes + t.scratch.size() + (discardable ? allocation : 0);

            // Source indices may jump between LODs. OMM descriptors are packed in BLAS order.
            uint32_t base = 0;
            t.usages.resize(ranges.size());
            t.links.resize(ranges.size());
            for (size_t i = 0; i < ranges.size(); ++i)
            {
                t.usages[i] = {ranges[i].count / 3, level, format};
                auto& attachment = t.links[i];
                attachment.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT;
                attachment.micromap = handle;
                attachment.indexType = VK_INDEX_TYPE_NONE_KHR;
                attachment.baseTriangle = base;
                base += t.usages[i].count;
                attachment.usageCountsCount = 1;
                attachment.pUsageCounts = &t.usages[i];
            }
            return {};
        }

        template <class Dispatch, class Barrier>
        Result<> record(VkCommandBuffer cmd, std::span<const Part> groups,
                        std::span<const Material> materials, std::span<const RayRange> ranges,
                        Buffer* vertices, Buffer* indices, bool packed,
                        Dispatch dispatch, Barrier barrier)
        {
            auto& t = *temp;
            ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Fill, .buffer = t.coverage.handle(), .bytes = headerBytes});
            vkCmdFillBuffer(cmd, t.coverage.handle(), 0, headerBytes, 0);
            barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            for (size_t i = 0; i < ranges.size(); ++i)
            {
                const auto& range = ranges[i];
                auto* albedo = materials[groups[range.group].material].albedo;
                Push push{};
                push.params.x = std::bit_cast<float>(range.first);
                push.mode = ivec4(t.links[i].baseTriangle, range.count / 3, t.descriptorWord, range.group);
                Inputs inputs{.vertices = &t.coverage,
                              .instances = vertices,
                              .extra = indices,
                              .auxiliary = &t.input,
                              .textures = {albedo}};
                // dispatch() orders each reuse of the tile buffer and the material summary.
                if (!i || range.group != ranges[i - 1].group)
                    EX_TRY(dispatch("BistroOpacityTiles.comp", inputs, push, (albedo->extent.width + 31) / 32,
                                    (albedo->extent.height + 31) / 32));
                EX_TRY(dispatch(packed ? "BistroOpacityBake_vertices.comp" : "BistroOpacityBake.comp", inputs,
                                push, (range.count / 3 + 63) / 64, 1));
            }
            VkBufferCopy copy{0, 0, t.counters.size()};
            ResourceEvents::copy(cmd, t.coverage.handle(), t.counters.handle(), copy);
            vkCmdCopyBuffer(cmd, t.coverage.handle(), t.counters.handle(), 1, &copy);
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_MICROMAP_BUILD_BIT_EXT, VK_ACCESS_2_SHADER_READ_BIT);
            build(cmd, 1, &t.info);
            barrier(VK_PIPELINE_STAGE_2_MICROMAP_BUILD_BIT_EXT, VK_ACCESS_2_MICROMAP_WRITE_BIT_EXT,
                    VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_MEMORY_READ_BIT);
            return {};
        }

        void complete()
        {
            const auto counters = temp->counters.mapped<uint32_t>();
            if (counters)
            {
                opaque = (*counters)[0];
                unknown = (*counters)[1];
                transparent = total - opaque - unknown;
                std::printf("Bistro OMM bake | %u opaque | %u transparent | %u unknown | %u microtriangles | "
                            "temporary %.2f MiB | retained %.2f MiB\n",
                            opaque, transparent, unknown, total, double(temporaryBytes) / 1048576.,
                            double(residentBytes()) / 1048576.);
            }
            temp.reset();
            if (discardable)
                release();
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
