#pragma once

#include <deque>
#include <list>
#include <memory>
#include "GraphImageBudget.h"
#include "GraphHeapLayout.h"
#include <span>
#include <vector>
#include "GraphImageCache.h"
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
            size_t reused{}, hits{}, extended{};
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
            _sizes.assign(plan.lifetimes.size(), {});
            auto& sizes = _sizes;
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
                                  bool pack, bool reuse, VkDeviceSize limit,
                                  std::source_location origin = std::source_location::current())
        {
            const auto priorSlots = _slots.size();
            const auto priorHeap = _nextHeap;
            auto result = bindRegions(gpu, device, properties, mode, blocks, bindings, pack, reuse, limit, origin);
            if (!result)
            {
                // Earlier submissions may still use the cache. Only discard this attempt's new regions.
                std::ranges::fill(bindings, nullptr);
                while (_slots.size() > priorSlots)
                    _slots.pop_back();
                for (auto& heap : _heaps)
                    if (heap && heap->id > priorHeap)
                        heap.reset();
            }
            return result;
        }

      private:
        Result<Usage> bindRegions(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::vector<GraphImageLayouts::Allocation>& blocks, std::span<Texture*> bindings,
                                  bool pack, bool reuse, VkDeviceSize limit, std::source_location origin)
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

            std::vector<GraphImageCache::Region> cache;
            std::vector<Slot*> cachedSlots;
            std::vector<GraphImageCache::Match> assignment;
            if (reuse)
            {
                for (auto& slot : _slots)
                {
                    if (slot.heap == SIZE_MAX)
                        return fail(ErrorKind::InvalidState, "Unbound scratch cache entry");
                    GraphImageCache::Region entry{slot.region.requirements.size, slot.offset, _heaps[slot.heap]->memory.type(),
                                                  slot.region.display, slot.owner._region && !slot.region.dedicated};
                    for (size_t j = 0; j < slot.size(); ++j)
                        entry.views.push_back({slot.image(j).extent, slot.image(j).format});
                    entry.heap = slot.heap;
                    entry.heapBytes = _heaps[slot.heap]->memory.size();
                    cache.push_back(std::move(entry));
                    cachedSlots.push_back(&slot);
                }
                for (const auto& block : blocks)
                    for (const auto& image : block.images)
                        if (image.slot >= _sizes.size())
                            return fail(ErrorKind::InvalidState, "Missing cache image requirements");
                assignment = GraphImageCache::assign(blocks, _sizes, cache, limit);
            }

            auto order = GraphImageOptimizer::bindingOrder(blocks);
            for (size_t n = 0; n < order.size(); ++n)
            {
                const auto index = order[n];
                const auto& group = blocks[index].images;
                for (const auto& image : group)
                    if (image.slot >= bindings.size() || bindings[image.slot])
                        return fail(ErrorKind::InvalidState, "Missing or duplicate scratch image binding");

                Slot* slot{};
                GraphImageCache::Match* match = index < assignment.size() ? &assignment[index] : nullptr;
                if (match && match->region != SIZE_MAX)
                {
                    slot = cachedSlots[match->region];
                    for (size_t j = 0; j < group.size(); ++j)
                    {
                        if (match->views[j] != SIZE_MAX)
                        {
                            ++usage.hits;
                            continue;
                        }
                        // Existing views keep their addresses and bindings, including
                        // those referenced by earlier submissions on the same queue.
                        match->views[j] = slot->size();
                        auto& image = slot->aliases.emplace_back();
                        auto prepared = prepareImage(gpu, device, mode, group[j], &slot->state, image);
                        if (!prepared || !cache[match->region].accepts(*prepared))
                        {
                            slot->aliases.pop_back();
                            if (!prepared)
                                return std::unexpected(std::move(prepared.error()));
                            return fail(ErrorKind::InvalidState, "Cached image requirements changed");
                        }
                        auto& heap = *_heaps[slot->heap];
                        auto status = image.bindImage(heap.memory, slot->offset);
                        if (!status)
                        {
                            slot->aliases.pop_back();
                            return std::unexpected(std::move(status.error()));
                        }
                        const auto& actual = *prepared;
                        // A new cached view can require stricter alignment at this
                        // already compatible offset. Preserve older frame layouts.
                        if (actual.requirements.alignment > slot->region.requirements.alignment)
                        {
                            auto layout = std::make_shared<GraphHeapLayout>(*heap.layout);
                            for (auto& region : *layout)
                                if (region.offset == slot->offset)
                                    region.alignment = actual.requirements.alignment;
                            heap.layout = std::move(layout);
                            slot->region.requirements.alignment = actual.requirements.alignment;
                        }
                        Memory::Tracker::imageBound(device, heap.memory.handle(),
                                                    {image.handle(), slot->offset, image.bindingBytes()});
                        ++usage.extended;
                    }
                    ++usage.reused;
                }
                else if (!reuse)
                {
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
                    if (slot)
                    {
                        ++usage.reused;
                        usage.hits += group.size();
                    }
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
                    auto& image = slot->image(match && match->region != SIZE_MAX ? match->views[j] : j);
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
                        resource.images.push_back({slot.image(j).handle(), offset, slot.image(j).bindingBytes()});
                }
                resource.image = resource.images.front().image;
                // Recycle vacant indices without renumbering surviving bindings.
                size_t heapIndex = 0;
                while (heapIndex < _heaps.size() && _heaps[heapIndex])
                    ++heapIndex;
                if (heapIndex == _heaps.size())
                    _heaps.emplace_back();
                _heaps[heapIndex] = std::make_unique<Heap>();
                auto& heap = *_heaps[heapIndex];
                heap.id = ++_nextHeap;
                auto layout = std::make_shared<GraphHeapLayout>();
                layout->reserve(block.placements.size());
                for (auto [index, offset] : block.placements)
                {
                    const auto& req = regions[index].requirements;
                    layout->push_back({offset, req.size, req.alignment});
                }
                heap.layout = std::move(layout);
                heap.padding = block.padding;
                EX_TRY(heap.memory.allocate(device, properties, block.requirements,
                                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, std::move(resource), block.dedicated));
                usage.added += heap.memory.size();
                for (auto [index, offset] : block.placements)
                {
                    auto& slot = *pending[index];
                    slot.heap = heapIndex;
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
                    usage.bytes += _heaps[slot->heap]->memory.size();
                    usage.padding += _heaps[slot->heap]->padding;
                }
            }
            return usage;
        }

      public:
        // Mark every recording, including frames that reuse the same compiled plan.
        void touch(const Usage& usage, uint64_t submission)
        {
            for (const auto& range : usage.ranges)
                _heaps[range.heap]->lastUse = submission;
        }

        void visitHeaps(auto&& visit) const
        {
            for (size_t i = 0; i < _heaps.size(); ++i)
                if (const auto& heap = _heaps[i])
                    visit(heap->id, heap->memory.size(), heap->lastUse, i, heap->layout);
        }

        std::vector<GraphImageBudget::Entry> idle(const GraphImageBudget& budget) const
        {
            std::vector<GraphImageBudget::Entry> entries;
            for (size_t i = 0; i < _heaps.size(); ++i)
                if (const auto& heap = _heaps[i])
                    entries.push_back({i, heap->memory.size(), heap->lastUse});
            return budget.victims(entries, UINT64_MAX);
        }

        void release(const GraphImageBudget::Entry& victim)
        {
            // All views and alias states must die before their backing memory.
            _slots.remove_if([&](const Slot& slot) { return slot.heap == victim.heap; });
            _heaps[victim.heap].reset();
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
            const Memory::Resource resource{.kind = Memory::Kind::Image, .extent = {extent.width, extent.height, 1},
                                            .origin = origin, .alias = slot->image(1).handle()};
            auto& owner = slot->owner;
            auto status = owner._storage.allocate(properties, req, resource);
            if (status)
                status = owner.createViews();
            if (status)
                status = slot->image(1).bindImage(owner._storage.allocation());
            if (!status)
            {
                _slots.pop_back();
                return std::unexpected(std::move(status.error()));
            }
            return slot;
        }

        // Called only after the renderer has drained submissions on resize or shutdown.
        void clear()
        {
            _independent.clear();
            _slots.clear();
            _heaps.clear();
            _requirements.clear();
            _sizes.clear();
        }

      private:
        static Result<GraphImageHeap::Region> prepareImage(VkPhysicalDevice gpu, VkDevice device, BarrierMode mode,
            const GraphImageLayouts::Request& request, Texture::AliasState* state, Texture& target)
        {
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.flags = state ? VK_IMAGE_CREATE_ALIAS_BIT : 0;
            ci.imageType = VK_IMAGE_TYPE_2D;
            ci.format = request.format;
            ci.mipLevels = ci.arrayLayers = 1;
            ci.samples = VK_SAMPLE_COUNT_1_BIT;
            ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT;

            VkImageFormatProperties limits{};
            auto status = vkGetPhysicalDeviceImageFormatProperties(gpu, ci.format, ci.imageType, ci.tiling,
                                                                   ci.usage, ci.flags, &limits);
            if (status == VK_ERROR_FORMAT_NOT_SUPPORTED)
                return GraphImageHeap::Region{};
            EX_TRY(checkResult(status, "vkGetPhysicalDeviceImageFormatProperties"));
            if (request.extent.width > limits.maxExtent.width || request.extent.height > limits.maxExtent.height ||
                !(limits.sampleCounts & ci.samples))
                return GraphImageHeap::Region{};

            ci.extent = {request.extent.width, request.extent.height, 1};
            EX_TRY(target.prepare(device, ci, mode, true));
            target._region = state;
            const auto& req = target._storage.requirements();
            return GraphImageHeap::Region{req.memory, request.display, req.dedicated};
        }

        Result<Slot*> prepareSlot(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::span<const GraphImageLayouts::Request> group, bool sharedRegion)
        {
            if (sharedRegion && mode == BarrierMode::Core)
                return nullptr;

            auto& slot = _slots.emplace_back();
            slot.region.display = group.front().display;
            slot.aliases.resize(group.size() - 1);
            auto& shared = slot.region.requirements;
            shared.memoryTypeBits = UINT32_MAX;
            for (size_t i = 0; i < group.size(); ++i)
            {
                auto prepared = prepareImage(gpu, device, mode, group[i], sharedRegion ? &slot.state : nullptr,
                                             slot.image(i));
                if (!prepared)
                {
                    _slots.pop_back();
                    return std::unexpected(std::move(prepared.error()));
                }
                const auto& actual = *prepared;
                if (group[i].format != group.front().format || !actual.requirements.size || (sharedRegion && actual.dedicated))
                {
                    _slots.pop_back();
                    return nullptr;
                }
                slot.region.dedicated = actual.dedicated;
                shared.alignment = std::max(shared.alignment, actual.requirements.alignment);
                shared.memoryTypeBits &= actual.requirements.memoryTypeBits;
                shared.size = std::max(shared.size, actual.requirements.size);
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
            DeviceAllocation memory;
            VkDeviceSize padding{};
            uint64_t lastUse{}, id{};
            GraphHeapSnapshot layout;
        };

        struct CachedRequirements
        {
            VkExtent2D extent;
            VkFormat format;
            GraphImageOptimizer::Requirements sizes;
        };
        std::vector<CachedRequirements> _requirements;
        std::vector<GraphImageOptimizer::Requirements> _sizes;

        // Destroy all images and views before releasing their backing memory.
        uint64_t _nextHeap{}; // Heap indices can be recycled, including on resize.
        std::vector<std::unique_ptr<Heap>> _heaps;
        // Erasing an idle region must not move any live Texture or AliasState.
        std::list<Slot> _slots;
        std::deque<Texture> _independent;
    };
} // namespace Eugenix::Vulkan
