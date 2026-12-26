#pragma once

#include <deque>
#include <span>
#include <vector>
#include "GraphImageOptimizer.h"
#include "RenderGraphCompiler.h"
#include "Texture.h"

namespace Eugenix::Vulkan
{
    // One graphics queue. Every logical image starts with a full overwrite on a switch.
    // The slot and its occupant pointer remain stable across frames and plan changes.
    class TransientImagePool
    {
      public:
        struct Slot
        {
            // Destroy borrowed views before the owner releases the backing store.
            Texture::AliasState state;
            Texture owner;
            std::deque<Texture> aliases;

            size_t size() const { return 1 + aliases.size(); }
            Texture& image(size_t i) { return i ? aliases[i - 1] : owner; }

            GraphImageHeap::Region region{};
            size_t heap = SIZE_MAX;
            VkDeviceSize offset{};
        };

        struct Range
        {
            size_t heap;
            VkDeviceSize offset, bytes;
        };

        struct Usage
        {
            size_t images{}, allocations{}, groups{}, largest{};
            VkDeviceSize added{}, saved{};
            VkDeviceSize bytes{}, padding{};
            std::vector<Range> ranges;
        };

        // Bind a compiled plan to the current resolution's cache. Never release a
        // live binding here: an earlier submission may still reference its view.
        Result<Usage> realize(VkPhysicalDevice gpu, VkDevice device,
                              const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                              std::span<const GraphTransientSlot> plan, std::span<Texture*> bindings,
                              bool reuse, std::source_location origin = std::source_location::current())
        {
            Usage usage;
            for (const auto& slot : plan)
            {
                const bool pair = slot.alias != SIZE_MAX;
                if (slot.owner >= bindings.size() || (pair && slot.alias >= bindings.size()))
                    return fail(ErrorKind::InvalidState, "Missing transient graph binding");

                auto& owner = bindings[slot.owner];
                if (pair && reuse && !owner && !bindings[slot.alias])
                {
                    Slot* shared{};
                    EX_ASSIGN(shared, createPair(gpu, device, properties, slot.extent, mode, slot.format, origin));
                    if (shared)
                    {
                        owner = &shared->owner;
                        bindings[slot.alias] = &shared->image(1);
                        usage.added += owner->allocationBytes();
                    }
                }

                const auto independent = [&](Texture*& target) -> Result<>
                {
                    if (target && (target->extent.width != slot.extent.width ||
                                   target->extent.height != slot.extent.height || target->format != slot.format))
                        return fail(ErrorKind::InvalidState, "Incompatible cached transient graph image");

                    // A borrowed image cannot remain bound after inspection pins the
                    // owner or after recompilation separates the two lifetimes.
                    if (!target || !target->allocationBytes())
                    {
                        auto& image = _independent.emplace_back();
                        EX_TRY(image.init(device, properties, slot.extent, slot.format, 1, VK_SAMPLE_COUNT_1_BIT,
                                          1, mode, VK_IMAGE_USAGE_STORAGE_BIT, origin));
                        target = &image;
                        usage.added += image.allocationBytes();
                    }
                    ++usage.allocations;
                    ++usage.images;
                    return {};
                };
                EX_TRY(independent(owner));
                if (pair)
                {
                    auto& alias = bindings[slot.alias];
                    if (reuse && alias && owner->_region && owner->_region == alias->_region)
                    {
                        ++usage.images;
                        usage.saved += owner->allocationBytes();
                    }
                    else
                        EX_TRY(independent(alias));
                }
            }
            return usage;
        }

        Result<GraphImageOptimizer::Stats> optimizeScratch(VkPhysicalDevice gpu, VkDevice device,
            const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
            const GraphImageLayouts::Plan& plan, GraphImageOptimizer::Blocks& blocks, bool fixedResolution)
        {
            std::vector<GraphImageOptimizer::Requirements> sizes(plan.lifetimes.size());
            for (const auto& block : blocks)
                for (const auto& image : block.images)
                {
                    if (image.slot >= sizes.size())
                        return fail(ErrorKind::InvalidState, "Missing scratch lifetime");
                    auto it = std::ranges::find_if(_requirements, [&](const CachedRequirements& entry)
                    {
                        return entry.format == image.format && entry.extent.width == image.extent.width &&
                               entry.extent.height == image.extent.height;
                    });
                    if (it != _requirements.end())
                    {
                        sizes[image.slot] = it->sizes;
                        continue;
                    }

                    // Probe each creation flag once per shape, without allocating device
                    // memory. Use the same image description and device-local mask as binding.
                    auto& size = sizes[image.slot];
                    for (bool alias : {false, true})
                    {
                        Slot* probe{};
                        EX_ASSIGN(probe, prepareSlot(gpu, device, properties, mode, {&image, 1}, alias));
                        if (probe)
                        {
                            (alias ? size.alias : size.single) = probe->region;
                            _slots.pop_back();
                        }
                        else if (!alias)
                            return fail(ErrorKind::Unsupported, "Unsupported scratch image");
                    }
                    _requirements.push_back({image.extent, image.format, size});
                }
            return GraphImageOptimizer::optimize(plan, blocks, sizes, fixedResolution);
        }

        // Reuse cached regions first, then pack only newly requested images. An earlier
        // submission can still reference any cached view, so bindings never move.
        Result<Usage> bindScratch(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::vector<GraphImageLayouts::Allocation>& blocks, std::span<Texture*> bindings,
                                  bool pack, std::source_location origin = std::source_location::current())
        {
            Usage usage;
            std::ranges::fill(bindings, nullptr);
            const auto matches = [](const Texture& image, const GraphImageLayouts::Request& request)
            {
                return image.format == request.format && image.extent.width == request.extent.width &&
                       image.extent.height == request.extent.height;
            };
            std::vector<Slot*> active(blocks.size()), pending;
            std::vector<GraphImageHeap::Region> regions;
            for (const auto& block : blocks)
                if (block.images.empty())
                    return fail(ErrorKind::InvalidState, "Empty scratch region");

            auto order = GraphImageOptimizer::bindingOrder(blocks);
            for (size_t n = 0; n < order.size(); ++n)
            {
                const auto index = order[n];
                const auto& group = blocks[index].images;
                for (const auto& image : group)
                    if (image.slot >= bindings.size() || bindings[image.slot])
                        return fail(ErrorKind::InvalidState, "Missing or duplicate scratch image binding");

                Slot* slot{};
                for (auto& cached : _slots)
                {
                    if (cached.heap == SIZE_MAX || cached.region.display != group.front().display ||
                        cached.size() < group.size() || std::ranges::find(active, &cached) != active.end())
                        continue;
                    size_t j = 0;
                    while (j < group.size() && matches(cached.image(j), group[j]))
                        ++j;
                    if (j == group.size() && (!slot || cached.size() < slot->size()))
                        slot = &cached;
                }
                if (!slot)
                {
                    EX_ASSIGN(slot, prepareSlot(gpu, device, properties, mode, group, group.size() > 1));
                    if (!slot)
                    {
                        if (group.size() == 1)
                            return fail(ErrorKind::Unsupported, "Unsupported scratch image");
                        // Retry a shorter prefix and keep the rejected view independent.
                        const auto last = group.back();
                        blocks[index].images.pop_back();
                        order.push_back(blocks.size());
                        blocks.push_back({{last}});
                        active.push_back(nullptr);
                        order.push_back(index);
                        continue;
                    }
                    pending.push_back(slot);
                    regions.push_back(slot->region);
                }

                active[index] = slot;
                VkDeviceSize total = 0, largest = 0;
                for (size_t j = 0; j < group.size(); ++j)
                {
                    auto& image = slot->image(j);
                    bindings[group[j].slot] = &image;
                    total += image.bindingBytes();
                    largest = std::max(largest, image.bindingBytes());
                }
                usage.images += group.size();
                usage.groups += group.size() > 1;
                usage.largest = std::max(usage.largest, group.size());
                usage.saved += total - largest;
            }

            auto plan = GraphImageHeap::pack(regions, pack);
            if (!plan)
                return std::unexpected(plan.error());
            for (const auto& block : *plan)
            {
                Memory::Resource resource{.kind = Memory::Kind::Image, .origin = origin};
                for (auto [index, offset] : block.placements)
                {
                    auto& slot = *pending[index];
                    for (size_t j = 0; j < slot.size(); ++j)
                        resource.images.push_back({slot.image(j).image, offset, slot.image(j).bindingBytes()});
                }
                resource.image = resource.images.front().image;
                auto& heap = _heaps.emplace_back();
                heap.device = device;
                heap.bytes = block.requirements.size;
                heap.padding = block.padding;
                EX_ASSIGN(heap.memory, allocateMemory(device, properties, block.requirements,
                                                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, std::move(resource),
                                                      0, block.dedicated));
                usage.added += heap.bytes;
                for (auto [index, offset] : block.placements)
                {
                    auto& slot = *pending[index];
                    slot.heap = _heaps.size() - 1;
                    slot.offset = offset;
                    for (size_t j = 0; j < slot.size(); ++j)
                        EX_TRY(slot.image(j).bindImage(heap.memory, offset));
                }
            }

            std::vector<bool> seen(_heaps.size());
            for (const auto* slot : active)
            {
                usage.ranges.push_back({slot->heap, slot->offset, slot->region.requirements.size});
                if (!seen[slot->heap])
                {
                    seen[slot->heap] = true;
                    ++usage.allocations;
                    usage.bytes += _heaps[slot->heap].bytes;
                    usage.padding += _heaps[slot->heap].padding;
                }
            }
            return usage;
        }

        // A null slot means that the caller should use independent render targets.
        Result<Slot*> createPair(VkPhysicalDevice gpu, VkDevice device,
                                 const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent,
                                 BarrierMode mode, VkFormat format = hdr,
                                 std::source_location origin = std::source_location::current())
        {
            Slot* slot{};
            const GraphImageLayouts::Request pair[]{{0, extent, format}, {1, extent, format}};
            EX_ASSIGN(slot, prepareSlot(gpu, device, properties, mode, pair, true));
            if (!slot)
                return nullptr;
            const auto& req = slot->region.requirements;
            const Memory::Resource resource{.kind = Memory::Kind::Image, .image = slot->owner.image,
                                            .extent = {extent.width, extent.height, 1}, .origin = origin,
                                            .alias = slot->image(1).image};
            EX_ASSIGN(slot->owner.memory, allocateMemory(device, properties, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, resource));
            slot->owner._allocationBytes = req.size;
            EX_TRY(slot->owner.bindImage(slot->owner.memory));
            EX_TRY(slot->image(1).bindImage(slot->owner.memory));
            return slot;
        }

        // Called only after the renderer has drained submissions on resize or shutdown.
        void clear()
        {
            _independent.clear();
            _slots.clear();
            _heaps.clear();
            _requirements.clear();
        }

      private:
        Result<Slot*> prepareSlot(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::span<const GraphImageLayouts::Request> group, bool sharedRegion)
        {
            if (sharedRegion && mode == BarrierMode::Core)
                return nullptr;

            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.flags = sharedRegion ? VK_IMAGE_CREATE_ALIAS_BIT : 0;
            ci.imageType = VK_IMAGE_TYPE_2D;
            ci.format = group.front().format;
            ci.mipLevels = ci.arrayLayers = 1;
            ci.samples = VK_SAMPLE_COUNT_1_BIT;
            ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT;

            VkImageFormatProperties limits{};
            auto status = vkGetPhysicalDeviceImageFormatProperties(gpu, ci.format, ci.imageType, ci.tiling,
                                                                   ci.usage, ci.flags, &limits);
            if (status == VK_ERROR_FORMAT_NOT_SUPPORTED)
                return nullptr;
            EX_TRY(checkResult(status, "vkGetPhysicalDeviceImageFormatProperties"));
            for (const auto& request : group)
                if (request.format != ci.format || request.extent.width > limits.maxExtent.width ||
                    request.extent.height > limits.maxExtent.height || !(limits.sampleCounts & ci.samples))
                    return nullptr;

            auto& slot = _slots.emplace_back();
            slot.region.display = group.front().display;
            slot.aliases.resize(group.size() - 1);
            auto& shared = slot.region.requirements;
            shared.memoryTypeBits = UINT32_MAX;
            for (size_t i = 0; i < group.size(); ++i)
            {
                auto* target = &slot.image(i);
                target->_region = sharedRegion ? &slot.state : nullptr;
                target->device = device;
                target->extent = group[i].extent;
                ci.extent = {target->extent.width, target->extent.height, 1};
                target->format = ci.format;
                target->mode = mode;
                EX_TRY(checkResult(vkCreateImage(device, &ci, nullptr, &target->image), "vkCreateImage (transient)"));

                VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
                info.image = target->image;
                VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
                VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &dedicated};
                vkGetImageMemoryRequirements2(device, &info, &req);
                if (sharedRegion && dedicated.requiresDedicatedAllocation)
                {
                    _slots.pop_back();
                    return nullptr;
                }
                slot.region.dedicated = dedicated.requiresDedicatedAllocation != 0;
                target->_bindingBytes = req.memoryRequirements.size;
                shared.alignment = std::max(shared.alignment, req.memoryRequirements.alignment);
                shared.memoryTypeBits &= req.memoryRequirements.memoryTypeBits;
                shared.size = std::max(shared.size, req.memoryRequirements.size);
            }
            // Intersect local types before packing so a common host-only type cannot
            // accidentally make two otherwise incompatible regions look compatible.
            for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
                if (!(properties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
                    shared.memoryTypeBits &= ~(1u << i);
            if (!shared.memoryTypeBits)
            {
                _slots.pop_back();
                return nullptr;
            }
            return &slot;
        }

        struct Heap
        {
            VkDevice device{};
            VkDeviceMemory memory{};
            VkDeviceSize bytes{}, padding{};
            Heap() = default;
            Heap(const Heap&) = delete;
            Heap& operator=(const Heap&) = delete;
            ~Heap() { freeMemory(device, memory); }
        };

        struct CachedRequirements
        {
            VkExtent2D extent;
            VkFormat format;
            GraphImageOptimizer::Requirements sizes;
        };
        std::vector<CachedRequirements> _requirements;

        // Destroy all images and views before releasing their backing memory.
        std::deque<Heap> _heaps;
        std::deque<Slot> _slots;
        std::deque<Texture> _independent;
    };
} // namespace Eugenix::Vulkan
