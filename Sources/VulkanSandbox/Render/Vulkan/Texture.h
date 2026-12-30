#pragma once
#include "Buffer.h"
#include "Image.h"
#include "ImageScope.h"
#include "BlockCompression.h"
#include <vector>
#include <array>

namespace Eugenix::Vulkan
{
    constexpr auto hdr = VK_FORMAT_R16G16B16A16_SFLOAT;
    constexpr auto depthFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
    constexpr auto depthBits = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    constexpr auto allStages = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    class Texture
    {
      public:
        VkImageViewCreateInfo viewDescription(uint32_t mip = VK_REMAINING_MIP_LEVELS) const
        {
            VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            info.image = handle();
            info.viewType = depthSlices > 1 ? VK_IMAGE_VIEW_TYPE_3D :
                            layers == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
            info.format = format;
            const bool full = mip == VK_REMAINING_MIP_LEVELS;
            info.subresourceRange = {aspect, full ? 0u : mip, full ? levels : 1u, 0, layers};
            return info;
        }

        VkImageView view(uint32_t mip = VK_REMAINING_MIP_LEVELS) const
        {
            if (mip == VK_REMAINING_MIP_LEVELS)
                return _view;
            return mip < _mipViews.size() ? _mipViews[mip] : VK_NULL_HANDLE;
        }

        VkImageView faceView(uint32_t face) const
        {
            return face < _faces.size() ? _faces[face] : VK_NULL_HANDLE;
        }

        [[nodiscard]] Result<VkDescriptorImageInfo> descriptor(VkSampler sampler,
                                                               uint32_t mip = VK_REMAINING_MIP_LEVELS) const
        {
            const auto selected = view(mip);
            if (!selected)
                return fail(ErrorKind::InvalidState, "Missing texture view or invalid descriptor mip level");
            return VkDescriptorImageInfo{sampler, selected, layout};
        }

        Texture() = default;
        Texture(const Texture&) = delete;
        Texture& operator=(const Texture&) = delete;
        ~Texture();

        Status init(const VulkanDeviceInfo& vk, VkExtent2D size, VkFormat format, uint32_t layers = 1,
                      VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, uint32_t levels = 1,
                      BarrierMode mode = BarrierMode::Synchronization2, VkImageUsageFlags extraUsage = 0,
                      std::source_location origin = std::source_location::current())
        {
            return initialize(vk.device, vk.memory, size, format, layers, samples, levels, mode, extraUsage,
                              origin, vk.enabled.apiVersion >= VK_API_VERSION_1_1);
        }

        Status init(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D size,
                      VkFormat format, uint32_t layers = 1, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT,
                      uint32_t levels = 1, BarrierMode mode = BarrierMode::Synchronization2,
                      VkImageUsageFlags extraUsage = 0, std::source_location origin = std::source_location::current())
        {
            return initialize(device, properties, size, format, layers, samples, levels, mode, extraUsage, origin, false);
        }

        static constexpr auto volumeUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

        Status initVolume(const VulkanDeviceInfo& vk, VkExtent3D size, VkFormat format = hdr,
                            BarrierMode mode = BarrierMode::Synchronization2,
                            std::source_location origin = std::source_location::current());

        uint32_t slices() const { return depthSlices; }
        VkImage handle() const { return _storage.handle(); }
        VkDeviceSize allocationBytes() const { return _storage.allocation().size(); }
        VkDeviceSize bindingBytes() const { return _storage.requirements().memory.size; }

        Status attachSwapchainImage(VkImage borrowedImage, VkImageView borrowedView,
                                      BarrierMode mode = BarrierMode::Synchronization2)
        {
            if (!borrowedView)
                return fail(ErrorKind::InvalidState, "Missing swapchain image view");
            EX_TRY(_storage.borrow(borrowedImage));
            this->mode = mode;
            _view = borrowedView;
            layout = VK_IMAGE_LAYOUT_UNDEFINED;
            return {};
        }

        void detachSwapchainImage()
        {
            if (_storage.device())
                return;
            _storage.reset();
            _view = {};
            layout = VK_IMAGE_LAYOUT_UNDEFINED;
        }

        void transition(VkCommandBuffer cmd, VkImageLayout next,
                        std::source_location origin = std::source_location::current())
        {
            if (mode == BarrierMode::Core)
            {
                transitionCore(cmd, next, origin);
                layout = next;
                return;
            }
            const bool handoff = changesOwner();
            const auto b = imageBarrier(next);
            submit(cmd, &b, 1, origin, !_storage.device(), handoff);
            layout = next;
        }

        // The entire pyramid stays in GENERAL while reducing. Publish only the
        // previous mip to its sampled view. The whole texture is sampled on exit.
        void publishMip(VkCommandBuffer cmd, uint32_t level,
                        std::source_location origin = std::source_location::current())
        {
            auto b = rangeBarrier(layout, layout, level, 1, 0, 1);
            if (mode == BarrierMode::FragmentCompute)
            {
                b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
                b.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
                b.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            }
            submit(cmd, &b, 1, origin, false);
        }

        // A group contains only adjacent, independent transitions. Keep it
        // local to one pass boundary. No Vulkan command may be recorded between adds.
        class Batch
        {
          public:
            Batch(VkCommandBuffer cmd, bool enabled, std::source_location origin = std::source_location::current())
                : _cmd(cmd), _enabled(enabled), _origin(origin) {}
            Batch(const Batch&) = delete;
            Batch& operator=(const Batch&) = delete;
            ~Batch() { flush(); }

            // Between addFace and finishColorImage(true), layout describes untouched
            // subresources. Each base-level face is attached exactly once.
            void addFace(Texture* texture, uint32_t face)
            {
                const auto b = texture->rangeBarrier(texture->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                     0, 1, face, 1);
                if (!_enabled || texture->mode != BarrierMode::FragmentCompute)
                {
                    flush();
                    submit(_cmd, &b, 1, _origin, false);
                    return;
                }
                reserve(texture);
                _images[_count++] = b;
            }

            void publishMip(Texture* texture, uint32_t level)
            {
                flush();
                texture->publishMip(_cmd, level, _origin);
            }

            void add(Texture* texture, VkImageLayout next)
            {
                if (texture->_region)
                {
                    flush();
                    texture->transition(_cmd, next, _origin);
                    return;
                }
                if (!_enabled || !texture->_storage.device() || texture->mode != BarrierMode::FragmentCompute)
                {
                    flush();
                    texture->transition(_cmd, next, _origin);
                    return;
                }
                reserve(texture);
                _images[_count++] = texture->imageBarrier(next);
                texture->layout = next;
            }

          private:
            void reserve(Texture* texture)
            {
                // A second use of the same image must observe the first transition.
                if (_count == _images.size())
                    flush();
                for (unsigned i = 0; i < _count; ++i)
                    if (_images[i].image == texture->handle())
                    {
                        flush();
                        break;
                    }
            }

            void flush()
            {
                if (_count)
                    submit(_cmd, _images.data(), _count, _origin, false);
                _count = 0;
            }

            VkCommandBuffer _cmd;
            bool _enabled;
            std::source_location _origin;
            std::array<VkImageMemoryBarrier2, 6> _images; // Four colors, resolve and depth.
            unsigned _count{};
        };

        Status upload(VkCommandBuffer cmd, const Buffer& source)
        {
            if (isBC5OrBC7(format))
            {
                // Compressed mips are encoded offline. Blitting into block formats is not supported.
                const BlockMipChain chain(extent, levels, layers);
                if (!chain.bytes || chain.bytes != source.size())
                    return fail(ErrorKind::Asset, "Invalid compressed texture mip chain");
                transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Upload, .image = handle(), .levels = levels, .layers = layers});
                vkCmdCopyBufferToImage(cmd, source.handle(), handle(), layout, levels, chain.copies.data());
                transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                return {};
            }

            transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layers};
            copy.imageExtent = {extent.width, extent.height, depthSlices};
            ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Upload, .image = handle(), .layers = layers});
            vkCmdCopyBufferToImage(cmd, source.handle(), handle(), layout, 1, &copy);
            finishColorImage(cmd);
            return {};
        }

        // Level zero of every layer must be ready. Only for blit-capable uncompressed color images.
        void finishColorImage(VkCommandBuffer cmd, bool separateFaces = false, bool batch = false)
        {
            if (separateFaces)
            {
                // All six base faces have been rendered. Higher mips still have
                // the entry layout, so join the two ranges before blitting.
                if (levels > 1)
                {
                    constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    const VkImageMemoryBarrier2 ranges[] = {
                        rangeBarrier(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, dst, 0, 1, 0, layers),
                        rangeBarrier(layout, dst, 1, levels - 1, 0, layers)};
                    if (batch)
                        submit(cmd, ranges, 2, std::source_location::current(), false);
                    else
                        for (const auto& range : ranges)
                            submit(cmd, &range, 1, std::source_location::current(), false);
                    layout = dst;
                }
                else
                    layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
            if (levels > 1)
            {
                if (layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
                    transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                buildMipChain(cmd);
            }
            transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        bool panorama{}, repeat{}, nearest{};
        VkFormat format{};
        VkExtent2D extent{};
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        uint32_t layers = 1, levels = 1;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;

      private:
        VkImageView _view{};
        std::vector<VkImageView> _mipViews;
        std::array<VkImageView, 6> _faces{};

        friend class TransientImagePool;
        // Shared by all images of one stable pool region, including across submissions.
        struct AliasState
        {
            Texture* current{};
        };
        AliasState* _region{};

        bool changesOwner() const
        {
            return _region && _region->current && _region->current != this;
        }

        VkImageMemoryBarrier2 rangeBarrier(VkImageLayout previous, VkImageLayout next, uint32_t mip,
                                           uint32_t count, uint32_t layer, uint32_t layerCount) const
        {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = handle();
            b.subresourceRange = {aspect, mip, count, layer, layerCount};
            b.oldLayout = previous;
            b.newLayout = next;
            ImageScope::apply(b, mode);
            return b;
        }

        VkImageMemoryBarrier2 imageBarrier(VkImageLayout next)
        {
            auto b = rangeBarrier(layout, next, 0, levels, 0, layers);
            if (changesOwner())
            {
                // The images share a region, possibly with different extents.
                // Discard on handoff and invalidate the previous occupant across submits.
                b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                b.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
                _region->current->layout = VK_IMAGE_LAYOUT_UNDEFINED;
            }
            if (_region)
                _region->current = this;
            return b;
        }

        static void submit(VkCommandBuffer cmd, const VkImageMemoryBarrier2* images, unsigned count,
                           std::source_location origin, bool swapchain, bool handoff = false)
        {
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            if (handoff)
            {
                // An image barrier on the new handle alone cannot cover the old handle's writes.
                memory.srcStageMask = images->srcStageMask;
                memory.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                memory.dstStageMask = images->dstStageMask;
                memory.dstAccessMask = images->dstAccessMask;
                dep.memoryBarrierCount = 1;
                dep.pMemoryBarriers = &memory;
            }
            dep.imageMemoryBarrierCount = count;
            dep.pImageMemoryBarriers = images;
            ResourceEvents::barriers2(cmd, dep, origin, swapchain);
            vkCmdPipelineBarrier2(cmd, &dep);
        }

        BarrierMode mode = BarrierMode::Synchronization2;
        uint32_t depthSlices = 1;

        Status initialize(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D size,
                            VkFormat format, uint32_t layers, VkSampleCountFlagBits samples, uint32_t levels,
                            BarrierMode mode, VkImageUsageFlags extraUsage, std::source_location origin, bool extended);
        Status createImage(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                             const VkImageCreateInfo& ci, BarrierMode mode, std::source_location origin, bool extended);
        Status prepare(VkDevice device, const VkImageCreateInfo& ci, BarrierMode mode, bool extended);
        Status bindImage(const DeviceAllocation& allocation, VkDeviceSize offset = 0);
        Status createViews(bool storageMips = false);
        void destroyViews();

        // The original samples do not request the synchronization2 device feature.
        void transitionCore(VkCommandBuffer cmd, VkImageLayout next, std::source_location origin)
        {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = handle();
            barrier.subresourceRange = {aspect, 0, levels, 0, layers};
            barrier.oldLayout = layout;
            barrier.newLayout = next;

            VkPipelineStageFlags src = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            VkPipelineStageFlags dst = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            barrier.srcAccessMask = layout == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            if (next == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
            {
                src = dst = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            }
            else if (next == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
            {
                src = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                dst = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = 0;
            }
            ResourceEvents::barrier(cmd, barrier, src, dst, origin, !_storage.device());
            vkCmdPipelineBarrier(cmd, src, dst, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        }

        // Blit each level from the previous one, respecting sRGB decoding and re-encoding.
        void buildMipChain(VkCommandBuffer cmd)
        {
            auto change =
                [&](uint32_t first, uint32_t count, VkImageLayout oldLayout, VkImageLayout newLayout)
            {
                VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.oldLayout = oldLayout;
                b.newLayout = newLayout;
                if (mode == BarrierMode::FragmentCompute)
                    ImageScope::apply(b, mode);
                else
                {
                    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
                    b.srcAccessMask = b.dstAccessMask =
                        VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
                }
                b.image = handle();
                b.subresourceRange = {aspect, first, count, 0, layers};
                submit(cmd, &b, 1, std::source_location::current(), false);
            };
            VkOffset3D size{int(extent.width), int(extent.height), 1};
            for (uint32_t level = 1; level < levels; level++)
            {
                change(level - 1, 1, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                VkImageBlit blit{};
                blit.srcSubresource = {aspect, level - 1, 0, layers};
                blit.dstSubresource = {aspect, level, 0, layers};
                blit.srcOffsets[1] = size;
                size.x = std::max(1, size.x / 2);
                size.y = std::max(1, size.y / 2);
                blit.dstOffsets[1] = size;
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::BlitRead, .image = handle(), .mip = level - 1, .layers = layers});
                ResourceEvents::add(cmd, {.op = ResourceEvents::Op::BlitWrite, .image = handle(), .mip = level, .layers = layers});
                vkCmdBlitImage(cmd, handle(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, handle(), layout, 1, &blit,
                               VK_FILTER_LINEAR);
            }
            change(levels - 1, 1, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        }
        Image _storage;
        VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    };
} // namespace Eugenix::Vulkan
