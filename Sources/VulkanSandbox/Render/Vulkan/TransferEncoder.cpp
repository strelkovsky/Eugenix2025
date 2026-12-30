#include "TransferEncoder.h"

#include "Buffer.h"
#include "ResourceEvents.h"
#include "Texture.h"
#include <algorithm>

namespace Eugenix::Vulkan
{
    namespace
    {
        using Op = ResourceEvents::Op;

        bool fits(VkDeviceSize size, VkDeviceSize offset, VkDeviceSize bytes)
        {
            return bytes && offset < size && bytes <= size - offset;
        }

        bool writable(const Buffer& dst, VkDeviceSize offset, VkDeviceSize bytes)
        {
            return dst.handle() && (dst.usage() & VK_BUFFER_USAGE_TRANSFER_DST_BIT) &&
                   fits(dst.size(), offset, bytes);
        }

        bool fits(const Texture& image, VkImageSubresourceLayers layers, VkOffset3D offset, VkExtent3D size)
        {
            const auto mip = layers.mipLevel;
            if (mip >= image.levels || mip >= 32 || !fits(image.layers, layers.baseArrayLayer, layers.layerCount) ||
                offset.x < 0 || offset.y < 0 || offset.z < 0)
                return false;
            const auto aspect = image.format == depthFormat || image.format == VK_FORMAT_D32_SFLOAT ?
                                    VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            return layers.aspectMask == aspect &&
                   fits(std::max(1u, image.extent.width >> mip), offset.x, size.width) &&
                   fits(std::max(1u, image.extent.height >> mip), offset.y, size.height) &&
                   fits(std::max(1u, image.slices() >> mip), offset.z, size.depth);
        }

        void imageEvent(VkCommandBuffer cmd, Op op, VkImage image, VkImageSubresourceLayers sub, uint32_t levels = 1)
        {
            ResourceEvents::add(cmd, {.op = op, .image = image, .mip = sub.mipLevel, .levels = levels,
                                      .layer = sub.baseArrayLayer, .layers = sub.layerCount,
                                      .depth = (sub.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0});
        }

        bool sameRange(VkImageSubresourceLayers a, VkImageSubresourceLayers b)
        {
            return a.mipLevel == b.mipLevel && a.baseArrayLayer == b.baseArrayLayer &&
                   a.layerCount == b.layerCount && a.aspectMask == b.aspectMask;
        }
    }

    void TransferEncoder::recordCopy(VkBuffer src, VkBuffer dst, VkBufferCopy region) const
    {
        ResourceEvents::copy(_cmd, src, dst, region);
        vkCmdCopyBuffer(_cmd, src, dst, 1, &region);
    }

    Status TransferEncoder::copyBuffer(const Buffer& src, const Buffer& dst, VkBufferCopy region) const
    {
        if (!_cmd || !src.handle() || src.deviceHandle() != dst.deviceHandle() || src.handle() == dst.handle() ||
            !(src.usage() & VK_BUFFER_USAGE_TRANSFER_SRC_BIT) || !fits(src.size(), region.srcOffset, region.size) ||
            !writable(dst, region.dstOffset, region.size))
            return fail(ErrorKind::InvalidState, "Invalid buffer copy");
        recordCopy(src.handle(), dst.handle(), region);
        return {};
    }

    Status TransferEncoder::fill(const Buffer& dst, VkDeviceSize offset, VkDeviceSize bytes, uint32_t value) const
    {
        if (!_cmd || offset % 4 || bytes % 4 || !writable(dst, offset, bytes))
            return fail(ErrorKind::InvalidState, "Invalid buffer fill");
        ResourceEvents::add(_cmd, {.op = Op::Fill, .buffer = dst.handle(), .offset = offset, .bytes = bytes});
        vkCmdFillBuffer(_cmd, dst.handle(), offset, bytes, value);
        return {};
    }

    Status TransferEncoder::update(const Buffer& dst, VkDeviceSize offset, std::span<const std::byte> data) const
    {
        if (!_cmd || offset % 4 || data.size() % 4 || data.size() > 65536 || !writable(dst, offset, data.size()))
            return fail(ErrorKind::InvalidState, "Invalid buffer update");
        ResourceEvents::add(_cmd, {.op = Op::Update, .buffer = dst.handle(), .offset = offset, .bytes = data.size()});
        vkCmdUpdateBuffer(_cmd, dst.handle(), offset, data.size(), data.data());
        return {};
    }

    Status TransferEncoder::copyImage(const Texture& src, const Texture& dst, std::span<const VkImageCopy> regions) const
    {
        // Sandbox copies use matching, uncompressed images already transitioned for transfer.
        if (!_cmd || !src.handle() || !dst.handle() || src.handle() == dst.handle() || src.aliases(dst) ||
            src.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL || dst.layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ||
            src.format != dst.format || isBC5OrBC7(src.format) || src.samples != dst.samples ||
            regions.empty() || regions.size() > UINT32_MAX)
            return fail(ErrorKind::InvalidState, "Invalid image copy");
        for (const auto& r : regions)
            if (r.srcSubresource.layerCount != r.dstSubresource.layerCount ||
                !fits(src, r.srcSubresource, r.srcOffset, r.extent) || !fits(dst, r.dstSubresource, r.dstOffset, r.extent))
                return fail(ErrorKind::InvalidState, "Invalid image copy region");

        // Several cascade rectangles can refer to the same subresource in one command.
        const VkImageCopy* previous{};
        for (const auto& r : regions)
        {
            if (!previous || !sameRange(previous->srcSubresource, r.srcSubresource))
                imageEvent(_cmd, Op::CopyRead, src.handle(), r.srcSubresource);
            if (!previous || !sameRange(previous->dstSubresource, r.dstSubresource))
                imageEvent(_cmd, Op::CopyWrite, dst.handle(), r.dstSubresource);
            previous = &r;
        }
        vkCmdCopyImage(_cmd, src.handle(), src.layout, dst.handle(), dst.layout, uint32_t(regions.size()), regions.data());
        return {};
    }

    void TransferEncoder::upload(VkBuffer src, VkImage dst, std::span<const VkBufferImageCopy> regions,
                                 VkDeviceSize bytes) const
    {
        if (regions.empty())
            return;
        const auto& first = regions.front();
        ResourceEvents::add(_cmd, {.op = Op::CopyRead, .buffer = src, .offset = first.bufferOffset, .bytes = bytes});
        imageEvent(_cmd, Op::Upload, dst, first.imageSubresource, uint32_t(regions.size()));
        vkCmdCopyBufferToImage(_cmd, src, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               uint32_t(regions.size()), regions.data());
    }

    void TransferEncoder::blit(VkImage src, VkImage dst, const VkImageBlit& region, VkFilter filter) const
    {
        imageEvent(_cmd, Op::BlitRead, src, region.srcSubresource);
        imageEvent(_cmd, Op::BlitWrite, dst, region.dstSubresource);
        vkCmdBlitImage(_cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, filter);
    }

    void TransferEncoder::readImage(VkImage src, VkBuffer dst, const VkBufferImageCopy& region, VkDeviceSize bytes) const
    {
        imageEvent(_cmd, Op::CopyRead, src, region.imageSubresource);
        ResourceEvents::add(_cmd, {.op = Op::CopyWrite, .buffer = dst, .offset = region.bufferOffset, .bytes = bytes});
        vkCmdCopyImageToBuffer(_cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, 1, &region);
    }

    Status TransferEncoder::readBuffers(std::span<const BufferRead> reads, const Buffer& dst) const
    {
        if (!_cmd || reads.empty())
            return fail(ErrorKind::InvalidState, "Invalid buffer readback");
        for (size_t i = 0; i < reads.size(); ++i)
        {
            const auto& [src, region] = reads[i];
            // Buffer::create adds TRANSFER_SRC for inspection even if the sample did not request it.
            if (!src || !src->handle() || src->deviceHandle() != dst.deviceHandle() || src->handle() == dst.handle() ||
                !fits(src->size(), region.srcOffset, region.size) || !writable(dst, region.dstOffset, region.size))
                return fail(ErrorKind::InvalidState, "Invalid buffer readback range");
            for (const auto& prior : reads.first(i))
                if (prior.region.dstOffset < region.dstOffset + region.size &&
                    region.dstOffset < prior.region.dstOffset + prior.region.size)
                    return fail(ErrorKind::InvalidState, "Overlapping buffer readback destinations");
        }

        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(_cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 1, &barrier, 0, nullptr, 0, nullptr);
        for (const auto& [src, region] : reads)
            recordCopy(src->handle(), dst.handle(), region);
        finishReadback();
        return {};
    }

    void TransferEncoder::finishReadback() const
    {
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0, 1, &barrier, 0, nullptr, 0, nullptr);
    }
} // namespace Eugenix::Vulkan
