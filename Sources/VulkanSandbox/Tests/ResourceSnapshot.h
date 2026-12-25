#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>
#include <glm/packing.hpp>
#include "Render/Vulkan/Texture.h"

namespace Eugenix::Vulkan
{
    // One outstanding copy at most. Only the frame fence that owns it can release the staging memory.
    class ResourceSnapshot
    {
      public:
        static constexpr unsigned side = 640;
        static constexpr size_t pageSize = 256;
        unsigned width{}, height{};
        std::vector<glm::vec4> pixels;
        std::array<unsigned char, pageSize> bytes{};
        size_t length{};
        std::optional<unsigned> pending;
        bool scalar{};
        float low{}, high{};

        Result<> copy(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory, VkCommandBuffer cmd,
                      const Buffer& source, size_t offset)
        {
            _bytes = std::min(pageSize, source.size() - offset);
            EX_TRY(reserve(device, memory));
            _source = {};
            copyBuffer(cmd, source.handle(), _readback->handle(), {offset, 0, _bytes});
            return {};
        }

        static void copyBuffer(VkCommandBuffer cmd, VkBuffer source, VkBuffer destination, VkBufferCopy region)
        {
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 1, &barrier, 0, nullptr, 0, nullptr);
            vkCmdCopyBuffer(cmd, source, destination, 1, &region);
            finish(cmd);
        }

        Result<> copy(VkDevice device, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& memory,
                      VkCommandBuffer cmd, Texture& source, unsigned mip, unsigned layer)
        {
            if (source.samples != VK_SAMPLE_COUNT_1_BIT)
                return fail(ErrorKind::Unsupported, "Multisampled image. Select the resolved target.");
            _source = {std::max(1u, source.extent.width >> mip), std::max(1u, source.extent.height >> mip)};
            const float scale = std::min(1.f, float(side) / std::max(_source.width, _source.height));
            _preview = {std::max(1u, unsigned(_source.width * scale)), std::max(1u, unsigned(_source.height * scale))};
            const bool depth = source.format == depthFormat || source.format == VK_FORMAT_D32_SFLOAT;
            _single = depth || source.format == VK_FORMAT_R32_SFLOAT || source.format == VK_FORMAT_R16_SFLOAT ||
                      source.format == VK_FORMAT_R8_UNORM;
            // Keep D32 and R32 in full precision. A depth blit cannot convert to a color format.
            _raw = depth || source.format == VK_FORMAT_R32_SFLOAT;
            _bytes = _raw ? size_t(_source.width) * _source.height * 4 : size_t(_preview.width) * _preview.height * 8;
            if (_bytes > 64 * 1024 * 1024)
                return fail(ErrorKind::Unsupported, "Plane exceeds the 64 MiB snapshot limit. Select a smaller mip.");
            if (!_raw)
            {
                VkFormatProperties src{}, dst{};
                vkGetPhysicalDeviceFormatProperties(gpu, source.format, &src);
                vkGetPhysicalDeviceFormatProperties(gpu, hdr, &dst);
                if (!(src.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
                    !(dst.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
                    return fail(ErrorKind::Unsupported, "No hardware blit support for this format.");
                if (!_scratch)
                {
                    auto status = _scratch.emplace().init(device, memory, {side, side}, hdr, 1,
                                                          VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core);
                    if (!status)
                    {
                        _scratch.reset();
                        return status;
                    }
                }
            }
            EX_TRY(reserve(device, memory));

            const auto prior = source.layout;
            source.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            const bool volume = source.slices() > 1;
            VkBufferImageCopy region{};
            region.imageSubresource = {VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT),
                                       mip, volume ? 0u : layer, 1};
            region.imageOffset.z = volume ? int(layer) : 0;
            region.imageExtent = {_source.width, _source.height, 1};
            if (!_raw)
            {
                _scratch->transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                VkImageBlit blit{};
                blit.srcSubresource = region.imageSubresource;
                blit.srcOffsets[0] = region.imageOffset;
                blit.srcOffsets[1] = {int(_source.width), int(_source.height), region.imageOffset.z + 1};
                blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.dstOffsets[1] = {int(_preview.width), int(_preview.height), 1};
                vkCmdBlitImage(cmd, source.handle(), source.layout, _scratch->handle(), _scratch->layout, 1,
                               &blit, VK_FILTER_NEAREST);
                _scratch->transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                region.imageSubresource = blit.dstSubresource;
                region.imageOffset = {};
                region.imageExtent = {_preview.width, _preview.height, 1};
            }
            vkCmdCopyImageToBuffer(cmd, _raw ? source.handle() : _scratch->handle(),
                                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, _readback->handle(), 1, &region);
            source.transition(cmd, prior);
            finish(cmd);
            return {};
        }

        Result<> resolve()
        {
            std::span<unsigned char> data;
            EX_ASSIGN(data, _readback->mapped<unsigned char>());
            if (!_source.width)
            {
                width = height = 0;
                length = _bytes;
                std::memcpy(bytes.data(), data.data(), length);
                return {};
            }
            length = 0;
            width = _preview.width;
            height = _preview.height;
            scalar = _single;
            low = std::numeric_limits<float>::max();
            high = -low;
            pixels.resize(width * height);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    const unsigned i = y * width + x;
                    auto& p = pixels[i];
                    if (_raw)
                    {
                        const unsigned index = (y * _source.height / height) * _source.width + x * _source.width / width;
                        float value;
                        std::memcpy(&value, data.data() + index * 4, 4);
                        p = {value, 0, 0, 1};
                    }
                    else
                    {
                        uint32_t pair[2];
                        std::memcpy(pair, data.data() + i * 8, 8);
                        p = glm::vec4(glm::unpackHalf2x16(pair[0]), glm::unpackHalf2x16(pair[1]));
                    }
                    if (std::isfinite(p.r))
                    {
                        low = std::min(low, p.r);
                        high = std::max(high, p.r);
                    }
                }
            if (low > high)
                low = high = 0;
            return {};
        }

      private:
        std::optional<Buffer> _readback;
        std::optional<Texture> _scratch;
        size_t _bytes{};
        VkExtent2D _source{}, _preview{};
        bool _raw{}, _single{};

        Result<> reserve(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory)
        {
            if (_readback && _readback->size() >= _bytes)
                return {};
            auto status = _readback.emplace().init(device, memory, _bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            if (!status)
                _readback.reset();
            return status;
        }

        static void finish(VkCommandBuffer cmd)
        {
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
            barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                 0, 1, &barrier, 0, nullptr, 0, nullptr);
        }
    };
} // namespace Eugenix::Vulkan
