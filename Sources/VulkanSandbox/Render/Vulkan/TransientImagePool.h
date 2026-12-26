#pragma once

#include <deque>
#include <span>
#include <vector>
#include "GraphImageHeap.h"
#include "GraphImageLayouts.h"
#include "RenderGraphCompiler.h"
#include "Texture.h"

namespace Eugenix::Vulkan
{
    // One graphics queue. Each slot is reused across frames and belongs to a single
    // resolution. Its two logical images must start with a full overwrite on every switch.
    class TransientImagePool
    {
      public:
        struct Slot
        {
            // Destruction order matters: release the borrowed image before its backing store.
            Texture owner;
            Texture alias;
            VkDeviceSize saved{}, ownerBytes{}, aliasBytes{};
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
            size_t images{}, allocations{};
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
                        bindings[slot.alias] = &shared->alias;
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
                    if (reuse && alias && owner->_alias == alias)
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

        // Reuse cached regions first, then pack only newly requested images. An earlier
        // submission can still reference any cached view, so bindings never move.
        Result<Usage> bindScratch(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::vector<GraphImageLayouts::Allocation>& blocks, std::span<Texture*> bindings,
                                  bool pack, std::source_location origin = std::source_location::current())
        {
            Usage usage;
            std::ranges::fill(bindings, nullptr);
            const auto matches = [&](const Texture& image, const GraphImageLayouts::Request& request)
            {
                return image.format == request.format && image.extent.width == request.extent.width &&
                       image.extent.height == request.extent.height && std::ranges::find(bindings, &image) == bindings.end();
            };
            std::vector<Slot*> active(blocks.size()), pending;
            std::vector<GraphImageHeap::Region> regions;
            // Pairs have priority over single images which can borrow an unused owner.
            for (bool pair : {true, false})
                for (size_t i = 0; i < blocks.size(); ++i)
                {
                    auto& [a, b] = blocks[i];
                    if (pair != (b.slot != SIZE_MAX))
                        continue;
                    if (a.slot >= bindings.size() || (pair && b.slot >= bindings.size()))
                        return fail(ErrorKind::InvalidState, "Missing scratch image binding");

                    auto& slot = active[i];
                    for (auto& cached : _slots)
                        if (cached.heap != SIZE_MAX && cached.region.display == a.display && matches(cached.owner, a) &&
                            (!pair || (cached.alias.image && matches(cached.alias, b))))
                        {
                            slot = &cached;
                            break;
                        }
                    if (!slot)
                    {
                        EX_ASSIGN(slot, prepareSlot(gpu, device, properties, a.extent, mode, a.format,
                                                    pair ? b.extent : VkExtent2D{}));
                        if (!slot)
                        {
                            if (!pair)
                                return fail(ErrorKind::Unsupported, "Unsupported scratch image");
                            // Revisit both as single images if the driver forbids aliasing.
                            const auto independent = b;
                            b = {SIZE_MAX};
                            blocks.push_back({independent});
                            active.push_back(nullptr);
                            continue;
                        }
                        slot->region.display = a.display;
                        pending.push_back(slot);
                        regions.push_back(slot->region);
                    }
                    bindings[a.slot] = &slot->owner;
                    ++usage.images;
                    if (pair)
                    {
                        bindings[b.slot] = &slot->alias;
                        ++usage.images;
                        usage.saved += slot->saved;
                    }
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
                    resource.images.push_back({slot.owner.image, offset, slot.ownerBytes});
                    if (slot.alias.image)
                        resource.images.push_back({slot.alias.image, offset, slot.aliasBytes});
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
                    slot.owner._bindingBytes = slot.ownerBytes;
                    slot.alias._bindingBytes = slot.aliasBytes;
                    EX_TRY(slot.owner.bindImage(heap.memory, offset));
                    if (slot.alias.image)
                        EX_TRY(slot.alias.bindImage(heap.memory, offset));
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
            EX_ASSIGN(slot, prepareSlot(gpu, device, properties, extent, mode, format, extent));
            if (!slot)
                return nullptr;
            const auto& req = slot->region.requirements;
            const Memory::Resource resource{.kind = Memory::Kind::Image, .image = slot->owner.image,
                                            .extent = {extent.width, extent.height, 1}, .origin = origin,
                                            .alias = slot->alias.image};
            EX_ASSIGN(slot->owner.memory, allocateMemory(device, properties, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, resource));
            slot->owner._allocationBytes = req.size;
            slot->alias._bindingBytes = slot->aliasBytes;
            EX_TRY(slot->owner.bindImage(slot->owner.memory));
            EX_TRY(slot->alias.bindImage(slot->owner.memory));
            return slot;
        }

        // Called only after the renderer has drained submissions on resize or shutdown.
        void clear()
        {
            _independent.clear();
            _slots.clear();
            _heaps.clear();
        }

      private:
        Result<Slot*> prepareSlot(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent,
                                  BarrierMode mode, VkFormat format, VkExtent2D aliasExtent)
        {
            const bool pair = aliasExtent.width != 0;
            if (pair && mode == BarrierMode::Core)
                return nullptr;

            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.flags = pair ? VK_IMAGE_CREATE_ALIAS_BIT : 0;
            ci.imageType = VK_IMAGE_TYPE_2D;
            ci.format = format;
            ci.extent = {extent.width, extent.height, 1};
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
            if (extent.width > limits.maxExtent.width || extent.height > limits.maxExtent.height ||
                aliasExtent.width > limits.maxExtent.width || aliasExtent.height > limits.maxExtent.height ||
                !(limits.sampleCounts & ci.samples))
                return nullptr;

            auto& slot = _slots.emplace_back();
            auto& shared = slot.region.requirements;
            shared.memoryTypeBits = UINT32_MAX;
            for (auto* target : {&slot.owner, &slot.alias})
            {
                if (target == &slot.alias && !pair)
                    break;
                target->device = device;
                target->extent = target == &slot.owner ? extent : aliasExtent;
                ci.extent = {target->extent.width, target->extent.height, 1};
                target->format = ci.format;
                target->mode = mode;
                EX_TRY(checkResult(vkCreateImage(device, &ci, nullptr, &target->image), "vkCreateImage (transient)"));

                VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
                info.image = target->image;
                VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
                VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &dedicated};
                vkGetImageMemoryRequirements2(device, &info, &req);
                if (pair && dedicated.requiresDedicatedAllocation)
                {
                    _slots.pop_back();
                    return nullptr;
                }
                slot.region.dedicated = dedicated.requiresDedicatedAllocation != 0;
                (target == &slot.owner ? slot.ownerBytes : slot.aliasBytes) = req.memoryRequirements.size;
                shared.alignment = std::max(shared.alignment, req.memoryRequirements.alignment);
                shared.memoryTypeBits &= req.memoryRequirements.memoryTypeBits;
                shared.size = std::max(shared.size, req.memoryRequirements.size);
                slot.saved += req.memoryRequirements.size;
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
            slot.saved -= shared.size;
            if (pair)
            {
                slot.owner._alias = &slot.alias;
                slot.alias._alias = &slot.owner;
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

        // Destroy all images and views before releasing their backing memory.
        std::deque<Heap> _heaps;
        std::deque<Slot> _slots;
        std::deque<Texture> _independent;
    };
} // namespace Eugenix::Vulkan
