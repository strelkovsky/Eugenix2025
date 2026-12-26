#pragma once

#include <deque>
#include <span>
#include <vector>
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
            VkDeviceSize saved{};
        };

        struct Usage
        {
            size_t images{}, allocations{};
            VkDeviceSize added{}, saved{};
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

        // Rebind a complete scratch set on plan changes. This pool is separate from the
        // lighting cache. Never release a view that may belong to a pending submission.
        Result<Usage> bindScratch(VkPhysicalDevice gpu, VkDevice device,
                                  const VkPhysicalDeviceMemoryProperties& properties, BarrierMode mode,
                                  std::vector<GraphImageLayouts::Allocation>& blocks, std::span<Texture*> bindings,
                                  std::source_location origin = std::source_location::current())
        {
            Usage usage;
            std::ranges::fill(bindings, nullptr);
            const auto matches = [&](const Texture& image, const GraphImageLayouts::Request& request)
            {
                return image.format == request.format && image.extent.width == request.extent.width &&
                       image.extent.height == request.extent.height && std::ranges::find(bindings, &image) == bindings.end();
            };
            // Reserve matching pairs before any single image borrows a cached owner.
            const auto planned = blocks.size();
            for (size_t i = 0; i < planned; ++i)
            {
                auto& [a, b] = blocks[i];
                if (a.slot >= bindings.size() || (b.slot != SIZE_MAX && b.slot >= bindings.size()))
                    return fail(ErrorKind::InvalidState, "Missing scratch image binding");
                if (b.slot == SIZE_MAX)
                    continue;
                Slot* pair{};
                for (auto& cached : _slots)
                    if (matches(cached.owner, a) && matches(cached.alias, b))
                    {
                        pair = &cached;
                        break;
                    }
                if (!pair)
                {
                    EX_ASSIGN(pair, createPair(gpu, device, properties, a.extent, mode, a.format, origin, b.extent));
                    if (!pair)
                    {
                        // Keep the inspector's block list in sync with the physical bindings.
                        const auto independent = b;
                        b = {SIZE_MAX};
                        blocks.push_back({independent});
                        continue;
                    }
                    usage.added += pair->owner.allocationBytes();
                }
                bindings[a.slot] = &pair->owner;
                bindings[b.slot] = &pair->alias;
                usage.images += 2;
                ++usage.allocations;
                usage.saved += pair->saved;
            }

            for (const auto& block : blocks)
                for (const auto& image : {block.owner, block.alias})
                {
                    if (image.slot == SIZE_MAX || bindings[image.slot])
                        continue;
                    auto& target = bindings[image.slot];
                    for (auto& cached : _independent)
                        if (matches(cached, image))
                        {
                            target = &cached;
                            break;
                        }
                    if (!target)
                        for (auto& cached : _slots)
                            if (matches(cached.owner, image))
                            {
                                target = &cached.owner;
                                break;
                            }
                    if (!target)
                    {
                        target = &_independent.emplace_back();
                        EX_TRY(target->init(device, properties, image.extent, image.format, 1, VK_SAMPLE_COUNT_1_BIT,
                                            1, mode, VK_IMAGE_USAGE_STORAGE_BIT, origin));
                        usage.added += target->allocationBytes();
                    }
                    ++usage.images;
                    ++usage.allocations;
                }
            return usage;
        }

        // A null slot means that the caller should use independent render targets.
        Result<Slot*> createPair(VkPhysicalDevice gpu, VkDevice device,
                                 const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent,
                                 BarrierMode mode, VkFormat format = hdr,
                                 std::source_location origin = std::source_location::current(),
                                 VkExtent2D aliasExtent = {})
        {
            if (mode == BarrierMode::Core)
                return nullptr;

            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.flags = VK_IMAGE_CREATE_ALIAS_BIT;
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
            if (!aliasExtent.width)
                aliasExtent = extent;
            if (extent.width > limits.maxExtent.width || extent.height > limits.maxExtent.height ||
                aliasExtent.width > limits.maxExtent.width || aliasExtent.height > limits.maxExtent.height ||
                !(limits.sampleCounts & ci.samples))
                return nullptr;

            auto& slot = _slots.emplace_back();
            VkMemoryRequirements shared{};
            shared.memoryTypeBits = UINT32_MAX;
            for (auto* target : {&slot.owner, &slot.alias})
            {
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
                if (dedicated.requiresDedicatedAllocation)
                {
                    _slots.pop_back();
                    return nullptr;
                }
                // Both images are bound at offset zero, aligned for either requirement.
                shared.memoryTypeBits &= req.memoryRequirements.memoryTypeBits;
                shared.size = std::max(shared.size, req.memoryRequirements.size);
                slot.saved += req.memoryRequirements.size;
            }
            constexpr auto flags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            if (!findMemoryType(properties, shared.memoryTypeBits, flags))
            {
                _slots.pop_back();
                return nullptr;
            }

            slot.saved -= shared.size;
            ci.extent = {extent.width, extent.height, 1};
            const Memory::Resource resource{.kind = Memory::Kind::Image, .image = slot.owner.image,
                                            .extent = ci.extent, .origin = origin, .alias = slot.alias.image};
            EX_ASSIGN(slot.owner.memory, allocateMemory(device, properties, shared, flags, resource));
            slot.owner._allocationBytes = shared.size;
            EX_TRY(slot.owner.bindImage(slot.owner.memory));
            EX_TRY(slot.alias.bindImage(slot.owner.memory));
            slot.owner._alias = &slot.alias;
            slot.alias._alias = &slot.owner;
            return &slot;
        }

        // Called only after the renderer has drained submissions on resize or shutdown.
        void clear()
        {
            _independent.clear();
            _slots.clear();
        }

      private:
        std::deque<Slot> _slots;
        std::deque<Texture> _independent;
    };
} // namespace Eugenix::Vulkan
