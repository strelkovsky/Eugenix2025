#pragma once

#include "DescriptorCache.h"
#include "DescriptorSets.h"
#include "PipelineCatalog.h"
#include "Sampler.h"
#include "Render/Vulkan/Texture.h"
#include <algorithm>
#include <array>
#include <span>
#include <type_traits>

namespace Eugenix::Vulkan
{
    // Alternative binding model for Renderer. The existing SPIR-V still names sets 0 and 1.
    class DescriptorHeaps
    {
        static constexpr uint32_t rayBase = 512, tlasSlot = rayBase + 256, firstRow = tlasSlot + 1;
        static constexpr uint32_t rowSize = 18; // 15 bindings, binding 13 has four images.
      public:
        static constexpr uint32_t materialSlot = TextureSamplers::Material, samplerCount = TextureSamplers::Count;

      private:
        struct Indices
        {
            uint32_t row;
            PersistentDescriptorCache::Samplers sampler; // 5..11 and 13
            uint32_t uniformRow;                         // Only pushed with persistent caching.
        };

        struct Heap
        {
            Buffer buffer;
            VkBindHeapInfoEXT info{VK_STRUCTURE_TYPE_BIND_HEAP_INFO_EXT};
            std::span<std::byte> mapped;
            bool local{};

            Status init(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory, VkDeviceSize bytes,
                          VkDeviceSize reserved, VkDeviceSize alignment, bool preferLocal)
            {
                const auto size = bytes + reserved + alignment - 1;
                constexpr auto usage =
                    VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
                if (preferLocal)
                {
                    Buffer candidate;
                    auto result = candidate.init(device, memory, size, usage, nullptr,
                                                 BufferMemory::HostCoherentDeviceLocal);
                    if (result)
                    {
                        buffer.swap(candidate);
                        local = true;
                    }
                    else if (result.error().result == VK_ERROR_DEVICE_LOST)
                        return result;
                }
                if (!local)
                    EX_TRY(buffer.init(device, memory, size, usage));
                const auto address = buffer.address();
                const auto pad = (alignment - address % alignment) % alignment;
                info.heapRange = {address + pad, bytes + reserved};
                info.reservedRangeOffset = bytes;
                info.reservedRangeSize = reserved;
                EX_ASSIGN(mapped, buffer.mapped<std::byte>());
                mapped = mapped.subspan(pad, bytes);
                return {};
            }
        };

        VkDevice device{};
        Heap resources, samplers;
        PFN_vkWriteResourceDescriptorsEXT writeResources{};
        PFN_vkCmdBindSamplerHeapEXT bindSamplers{};
        PFN_vkCmdBindResourceHeapEXT bindResources{};
        PFN_vkCmdPushDataEXT pushData{};
        std::array<VkSampler, samplerCount> handles{};
        uint32_t stride{}, samplerStride{}, pushBytes{}, rows{}, first{}, used{}, peak{};
        std::vector<PersistentDescriptorCache> caches;
        PersistentDescriptorCache* cache{};
        VkDescriptorSetAndBindingMappingEXT entries[2][17]{};
        VkShaderDescriptorSetAndBindingMappingInfoEXT mappings[2]{};

        // Graphics samples the material maps, compute uses the albedo table and TLAS.
        void mapBindings(uint32_t compute)
        {
            auto& info = mappings[compute];
            info.sType = VK_STRUCTURE_TYPE_SHADER_DESCRIPTOR_SET_AND_BINDING_MAPPING_INFO_EXT;
            info.pMappings = entries[compute];
            auto add = [&](uint32_t set, uint32_t binding) -> VkDescriptorSetAndBindingMappingEXT& {
                auto& item = entries[compute][info.mappingCount++];
                item.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_AND_BINDING_MAPPING_EXT;
                item.descriptorSet = set;
                item.firstBinding = binding;
                item.bindingCount = 1;
                item.resourceMask = VK_SPIRV_RESOURCE_TYPE_ALL_EXT;
                return item;
            };
            for (uint32_t i = 0; i < 15; ++i)
            {
                auto& item = add(0, i);
                item.source = VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_PUSH_INDEX_EXT;
                auto& src = item.sourceData.pushIndex;
                src.heapOffset = (firstRow + (i == 14 ? 17 : i)) * stride;
                src.pushOffset = pushBytes;
                if (i == 0 && persistent())
                    src.pushOffset += uint32_t(offsetof(Indices, uniformRow));
                src.heapIndexStride = rowSize * stride;
                src.heapArrayStride = stride;
                if ((i >= 5 && i <= 11) || i == 13)
                {
                    src.samplerPushOffset = pushBytes + 4 * (1 + (i == 13 ? 7 : i - 5));
                    src.samplerHeapIndexStride = samplerStride;
                }
            }

            auto& maps = add(1, 0);
            maps.source = VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_CONSTANT_OFFSET_EXT;
            maps.sourceData.constantOffset.heapOffset = compute ? rayBase * stride : 0;
            maps.sourceData.constantOffset.heapArrayStride = stride;
            // Ray alpha tests keep their original repeat sampler and explicit LOD.
            maps.sourceData.constantOffset.samplerHeapOffset = (compute ? uint32_t(TextureSamplers::Repeat) : materialSlot) * samplerStride;
            if (compute)
            {
                auto& scene = add(1, 1);
                scene.source = VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_CONSTANT_OFFSET_EXT;
                scene.sourceData.constantOffset.heapOffset = tlasSlot * stride;
            }
        }

        VkHostAddressRangeEXT destination(uint32_t index)
        {
            return {resources.mapped.data() + index * stride, stride};
        }

        uint32_t indexBytes() const
        {
            return persistent() ? sizeof(Indices) : offsetof(Indices, uniformRow);
        }

      public:
        // Preserve the logical SPIR-V interface even when no VkPipelineLayout is created.
        static void describe(Pipelines::Layout& description, uint32_t pushBytes)
        {
            DrawBindings::describeHeap(description, pushBytes);
            description.bindings.push_back({1, 0, rayBase, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                            VK_SHADER_STAGE_FRAGMENT_BIT});
            description.bindings.push_back({1, 0, tlasSlot - rayBase, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                            VK_SHADER_STAGE_COMPUTE_BIT});
            description.bindings.push_back({1, 1, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
                                            VK_SHADER_STAGE_COMPUTE_BIT});
        }

        struct Stats
        {
            uint32_t binds{}, resourceHits{}, uniformHits{}, calls{}, writes{};

            void add(const Stats& frame)
            {
                binds += frame.binds;
                resourceHits += frame.resourceHits;
                uniformHits += frame.uniformHits;
                calls += frame.calls;
                writes += frame.writes;
            }
        };

        Stats stats{};

        const char* memoryName() const
        {
            if (resources.local != samplers.local)
                return resources.local ? "local resources, host samplers" : "host resources, local samplers";
            return resources.local ? "local" : "host";
        }

        bool persistent() const
        {
            return !caches.empty();
        }

        void invalidate()
        {
            // Drop host keys only. Rewrites still wait for begin() on the relevant frame slot.
            for (auto& slot : caches)
                slot.invalidate();
        }

        Status init(VkDevice logical, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      uint32_t frames, uint32_t maxDraws, uint32_t constants, bool cacheDescriptors,
                      bool preferLocal, const TextureSamplers& filters)
        {
            device = logical;
            handles = filters.handles;
            rows = maxDraws;
            pushBytes = constants;
            VkPhysicalDeviceDescriptorHeapPropertiesEXT props{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_PROPERTIES_EXT};
            VkPhysicalDeviceProperties2 physical{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            physical.pNext = &props;
            vkGetPhysicalDeviceProperties2(gpu, &physical);
            const auto align = [](VkDeviceSize value, VkDeviceSize unit) {
                return (value + unit - 1) / unit * unit;
            };
            const auto slot =
                align(std::max(props.imageDescriptorSize, props.bufferDescriptorSize),
                      std::max(props.imageDescriptorAlignment, props.bufferDescriptorAlignment));
            const auto filter = align(props.samplerDescriptorSize, props.samplerDescriptorAlignment);
            const auto bytes = (firstRow + VkDeviceSize(rows) * frames * rowSize) * slot;
            if (cacheDescriptors && constants + sizeof(Indices) <= props.maxPushDataSize)
            {
                caches.reserve(frames);
                for (uint32_t i = 0; i < frames; ++i)
                    caches.emplace_back(rows);
            }
            if (bytes > UINT32_MAX ||
                bytes + props.minResourceHeapReservedRange > props.maxResourceHeapSize ||
                samplerCount * filter + props.minSamplerHeapReservedRange > props.maxSamplerHeapSize ||
                constants + indexBytes() > props.maxPushDataSize)
                return fail(ErrorKind::Unsupported, "Descriptor heap or push data limits");
            stride = uint32_t(slot);
            samplerStride = uint32_t(filter);
            const auto load = [&](auto& fn, const char* name) {
                fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(
                    vkGetDeviceProcAddr(device, name));
                return fn != nullptr;
            };
            PFN_vkWriteSamplerDescriptorsEXT writeSamplers{};
            if (!load(writeResources, "vkWriteResourceDescriptorsEXT") ||
                !load(writeSamplers, "vkWriteSamplerDescriptorsEXT") ||
                !load(bindSamplers, "vkCmdBindSamplerHeapEXT") ||
                !load(bindResources, "vkCmdBindResourceHeapEXT") || !load(pushData, "vkCmdPushDataEXT"))
                return fail(ErrorKind::Unsupported, "Missing descriptor heap entry points");

            EX_TRY(resources.init(device, memory, bytes, props.minResourceHeapReservedRange,
                                  props.resourceHeapAlignment, preferLocal));
            EX_TRY(samplers.init(device, memory, samplerCount * filter, props.minSamplerHeapReservedRange,
                                 props.samplerHeapAlignment, preferLocal));
            VkHostAddressRangeEXT targets[samplerCount]{};
            for (uint32_t i = 0; i < samplerCount; ++i)
                targets[i] = {samplers.mapped.data() + i * filter, filter};
            EX_TRY(checkResult(writeSamplers(device, samplerCount, filters.descriptions.data(), targets),
                               "vkWriteSamplerDescriptorsEXT"));
            mapBindings(0);
            mapBindings(1);
            return {};
        }

        VkDeviceSize bytes() const
        {
            return resources.buffer.size() + samplers.buffer.size();
        }

        uint32_t peakRows() const
        {
            return peak;
        }

        void begin(VkCommandBuffer cmd, uint32_t frame)
        {
            // Renderer has already waited for this frame slot's fence.
            first = frame * rows;
            used = 0;
            stats = {};
            if (persistent())
            {
                cache = &caches[frame];
                cache->begin();
            }
            bindSamplers(cmd, &samplers.info);
            bindResources(cmd, &resources.info);
        }

        const VkShaderDescriptorSetAndBindingMappingInfoEXT* mapping(VkPipelineBindPoint point) const
        {
            return &mappings[point == VK_PIPELINE_BIND_POINT_COMPUTE];
        }

        void push(VkCommandBuffer cmd, uint32_t offset, const void* data, size_t size) const
        {
            VkPushDataInfoEXT info{VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT};
            info.offset = offset;
            info.data = {data, size};
            pushData(cmd, &info);
        }

        Status table(std::span<Texture* const> textures, VkDeviceAddress tlas = 0)
        {
            if (textures.empty() || textures.size() > (tlas ? tlasSlot - rayBase : rayBase))
                return fail(ErrorKind::InvalidState, "Invalid descriptor heap texture table");
            uint32_t index = tlas ? rayBase : 0;
            VkResourceDescriptorInfoEXT entry{VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT};
            for (const auto* texture : textures)
            {
                const auto view = texture->viewDescription();
                VkImageDescriptorInfoEXT image{VK_STRUCTURE_TYPE_IMAGE_DESCRIPTOR_INFO_EXT};
                image.pView = &view;
                image.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                entry.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                entry.data.pImage = &image;
                auto dst = destination(index++);
                EX_TRY(checkResult(writeResources(device, 1, &entry, &dst), "Write heap texture"));
            }
            if (tlas)
            {
                const VkDeviceAddressRangeEXT address{tlas, 0};
                entry.type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
                entry.data.pAddressRange = &address;
                auto dst = destination(tlasSlot);
                EX_TRY(checkResult(writeResources(device, 1, &entry, &dst), "Write heap TLAS"));
            }
            return {};
        }

        Status bind(VkCommandBuffer cmd, const DescriptorKey& key, uint32_t offset, const auto& viewDescription)
        {
            if (used == rows)
                return fail(ErrorKind::InvalidState, "Per-frame descriptor heap exhausted");
            Indices indices{};
            const auto draw = used++;
            peak = std::max(peak, used);
            ++stats.binds;
            indices.row = indices.uniformRow = first + draw;
            PersistentDescriptorCache::Match match{};
            if (cache)
            {
                match = cache->resolve(key, draw, offset);
                indices.row = first + match.row;
                stats.resourceHits += match.resources;
                stats.uniformHits += match.uniform;
                if (match.resources)
                    indices.sampler = *match.samplers;
                if (match.resources && match.uniform)
                {
                    push(cmd, pushBytes, &indices, indexBytes());
                    return {};
                }
            }

            // The two parts occupy disjoint columns of the original heap, with no extra GPU allocation.
            VkResourceDescriptorInfoEXT descriptors[rowSize];
            VkHostAddressRangeEXT targets[rowSize];
            VkDeviceAddressRangeEXT addresses[6];
            VkImageViewCreateInfo views[12];
            VkImageDescriptorInfoEXT images[12];
            uint32_t count = 0;
            auto add = [&](uint32_t slot, VkDescriptorType type) -> VkResourceDescriptorDataEXT& {
                const uint32_t row = slot == 0 ? indices.uniformRow : indices.row;
                targets[count] = destination(firstRow + row * rowSize + slot);
                auto& entry = descriptors[count++];
                entry = {VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT};
                entry.type = type;
                return entry.data;
            };

            const uint32_t firstBuffer = match.uniform ? 1 : 0;
            const uint32_t endBuffer = match.resources ? 1 : 6;
            for (uint32_t i = firstBuffer; i < endBuffer; ++i)
            {
                const auto& buffer = key.buffers[i];
                if (!buffer.buffer)
                    continue;
                VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
                info.buffer = buffer.buffer;
                const auto address = vkGetBufferDeviceAddress(device, &info);
                if (!address)
                    return fail(ErrorKind::InvalidState, "No device address for descriptor heap buffer");
                addresses[i] = {address + buffer.offset + (i ? 0 : offset), buffer.range};
                const auto type =
                    i == 0 || i == 5 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                add(i == 5 ? 17 : i, type).pAddressRange = &addresses[i];
            }

            for (uint32_t i = 0; !match.resources && i < 12; ++i)
            {
                const auto& image = key.images[i];
                if (!image.imageView)
                    continue;
                views[i] = viewDescription(i);
                images[i] = {VK_STRUCTURE_TYPE_IMAGE_DESCRIPTOR_INFO_EXT, nullptr, &views[i],
                             image.imageLayout};
                add(5 + i, i == 7 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
                    .pImage = &images[i];
                if (i < 7)
                {
                    const auto it = std::find(handles.begin(), handles.end(), image.sampler);
                    if (it == handles.end())
                        return fail(ErrorKind::InvalidState, "Unknown sampler in descriptor heap");
                    indices.sampler[i] = uint32_t(it - handles.begin());
                }
            }
            if (count)
            {
                ++stats.calls;
                stats.writes += count;
                EX_TRY(checkResult(writeResources(device, count, descriptors, targets),
                                   "vkWriteResourceDescriptorsEXT"));
            }
            if (cache && !match.resources)
                *match.samplers = indices.sampler;
            push(cmd, pushBytes, &indices, indexBytes());
            return {};
        }
    };
} // namespace Eugenix::Vulkan
