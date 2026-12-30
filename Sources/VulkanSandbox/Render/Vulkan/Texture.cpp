#include "Texture.h"
#include "Resources.h"
#include <bit>

namespace Eugenix::Vulkan
{
    Texture::~Texture()
    {
        destroyViews();
    }

    void Texture::destroyViews()
    {
        const auto device = _storage.device();
        if (!device)
            return; // The swapchain owns both the image and its view.

        for (auto v : _mipViews)
            vkDestroyImageView(device, v, nullptr);
        for (auto face : _faces)
            if (face)
                vkDestroyImageView(device, face, nullptr);
        if (_view)
            vkDestroyImageView(device, _view, nullptr);
        _mipViews.clear();
        _faces = {};
        _view = {};
    }

    Status Texture::initialize(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                                 VkExtent2D size, VkFormat format, uint32_t layers, VkSampleCountFlagBits samples,
                                 uint32_t levels, BarrierMode mode, VkImageUsageFlags extraUsage,
                                 std::source_location origin, bool extended)
    {
        if (mode == BarrierMode::Core && levels > 1)
            return fail(ErrorKind::Unsupported, "Mip generation requires synchronization2");
        if ((layers != 1 && layers != 6) || (layers == 6 && size.width != size.height) ||
            !levels || levels > uint32_t(std::bit_width(std::max(size.width, size.height))) ||
            (samples != VK_SAMPLE_COUNT_1_BIT && levels != 1))
            return fail(ErrorKind::Initialization, "Invalid 2D texture dimensions or mip count");

        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {size.width, size.height, 1};
        ci.mipLevels = levels;
        ci.arrayLayers = layers;
        ci.samples = samples;
        ci.flags = layers == 6 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        if (format == depthFormat || format == VK_FORMAT_D32_SFLOAT)
        {
            ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            if (format == VK_FORMAT_D32_SFLOAT)
                ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        }
        else if (samples != VK_SAMPLE_COUNT_1_BIT)
            ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        else
        {
            ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            if (format == VK_FORMAT_R32_SFLOAT || format == VK_FORMAT_R16_SFLOAT ||
                format == VK_FORMAT_R16G16_SFLOAT || format == VK_FORMAT_R8G8B8A8_UNORM || format == hdr)
                ci.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            if (format == hdr)
                ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        }

        if (samples == VK_SAMPLE_COUNT_1_BIT)
            ci.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT; // Inspector snapshots.
        ci.usage |= extraUsage;
        return createImage(device, properties, ci, mode, origin, extended);
    }

    Status Texture::initVolume(const VulkanDeviceInfo& vk, VkExtent3D size, VkFormat format,
                                 BarrierMode mode, std::source_location origin)
    {
        if (size.depth < 2 || isBC5OrBC7(format) || format == depthFormat || format == VK_FORMAT_D32_SFLOAT)
            return fail(ErrorKind::Unsupported, "Invalid storage volume");

        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_3D;
        ci.format = format;
        ci.extent = size;
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = volumeUsage;
        return createImage(vk.device, vk.memory, ci, mode, origin, vk.enabled.apiVersion >= VK_API_VERSION_1_1);
    }

    Status Texture::prepare(VkDevice device, const VkImageCreateInfo& ci, BarrierMode mode, bool extended)
    {
        EX_TRY(_storage.create(device, ci, extended));
        this->mode = mode;
        extent = {ci.extent.width, ci.extent.height};
        depthSlices = ci.extent.depth;
        format = ci.format;
        layers = ci.arrayLayers;
        levels = ci.mipLevels;
        samples = ci.samples;
        aspect = format == depthFormat ? depthBits :
                 format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        return {};
    }

    Status Texture::createImage(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                                  const VkImageCreateInfo& ci, BarrierMode mode, std::source_location origin,
                                  bool extended)
    {
        EX_TRY(prepare(device, ci, mode, extended));
        const auto kind = aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? Memory::Kind::Depth : Memory::Kind::Image;
        auto status = _storage.allocate(properties, _storage.requirements().memory,
                                        {.kind = kind, .extent = ci.extent, .origin = origin});
        if (status)
            status = createViews(levels > 1 && (ci.usage & VK_IMAGE_USAGE_STORAGE_BIT));
        if (!status)
        {
            destroyViews();
            _storage.reset();
            // The wrapper may be reused for a borrowed color image after a failed depth allocation.
            format = VK_FORMAT_UNDEFINED;
            extent = {};
            depthSlices = layers = levels = 1;
            samples = VK_SAMPLE_COUNT_1_BIT;
            aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            this->mode = BarrierMode::Synchronization2;
        }
        return status;
    }

    Status Texture::validateUpload(VkDevice device, size_t bytes) const
    {
        if (!view() || !device || _storage.device() != device || samples != VK_SAMPLE_COUNT_1_BIT ||
            aspect != VK_IMAGE_ASPECT_COLOR_BIT)
            return fail(ErrorKind::InvalidState, "Invalid texture upload target");

        if (isBC5OrBC7(format))
        {
            const BlockMipChain chain(extent, levels, layers);
            if (!chain.bytes || chain.bytes != bytes)
                return fail(ErrorKind::Asset, "Invalid compressed texture mip chain");
            return {};
        }

        size_t texel{};
        switch (format)
        {
        case VK_FORMAT_R8_UNORM:
            texel = 1;
            break;
        case VK_FORMAT_R16_UINT:
        case VK_FORMAT_R16_SFLOAT:
            texel = 2;
            break;
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_SRGB:
        case VK_FORMAT_R8G8B8A8_SNORM:
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_B8G8R8A8_SRGB:
        case VK_FORMAT_R16G16_SFLOAT:
        case VK_FORMAT_R32_UINT:
        case VK_FORMAT_R32_SFLOAT:
            texel = 4;
            break;
        case VK_FORMAT_R16G16B16A16_SFLOAT:
        case VK_FORMAT_R32G32_SFLOAT:
            texel = 8;
            break;
        case VK_FORMAT_R32G32B32A32_UINT:
        case VK_FORMAT_R32G32B32A32_SFLOAT:
            texel = 16;
            break;
        default:
            return fail(ErrorKind::Unsupported, "Unsupported texture upload format");
        }

        // Uncompressed uploads supply only level zero. The remaining levels are generated on the GPU.
        if (bytes != texel * extent.width * extent.height * depthSlices * layers)
            return fail(ErrorKind::Asset, "Invalid texture upload byte count");
        return {};
    }

    Status Texture::upload(VkCommandBuffer cmd, const Buffer& source, size_t offset, size_t bytes)
    {
        if (!cmd || !(source.usage() & VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
            offset > source.size() || bytes > source.size() - offset || offset % 16)
            return fail(ErrorKind::InvalidState, "Invalid staging texture region");
        EX_TRY(validateUpload(source.deviceHandle(), bytes));
        transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        if (isBC5OrBC7(format))
        {
            BlockMipChain chain(extent, levels, layers);
            for (uint32_t mip = 0; mip < levels; ++mip)
                chain.copies[mip].bufferOffset += offset;
            ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Upload, .image = handle(), .levels = levels, .layers = layers});
            vkCmdCopyBufferToImage(cmd, source.handle(), handle(), layout, levels, chain.copies.data());
            transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        else
        {
            VkBufferImageCopy copy{};
            copy.bufferOffset = offset;
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layers};
            copy.imageExtent = {extent.width, extent.height, depthSlices};
            ResourceEvents::add(cmd, {.op = ResourceEvents::Op::Upload, .image = handle(), .layers = layers});
            vkCmdCopyBufferToImage(cmd, source.handle(), handle(), layout, 1, &copy);
            finishColorImage(cmd);
        }
        return {};
    }

    Status Texture::bindImage(const DeviceAllocation& allocation, VkDeviceSize offset)
    {
        EX_TRY(_storage.bind(allocation, offset));
        return createViews();
    }

    Status Texture::createViews(bool storageMips)
    {
        auto info = viewDescription();
        auto create = [&]() { return CreateImageView(_storage.device(), nullptr, info); };
        EX_ASSIGN(_view, create());
        if (storageMips)
        {
            _mipViews.resize(levels);
            info.subresourceRange.levelCount = 1;
            for (uint32_t level = 0; level < levels; ++level)
            {
                info.subresourceRange.baseMipLevel = level;
                EX_ASSIGN(_mipViews[level], create());
            }
        }
        if (layers == 6)
        {
            info.viewType = VK_IMAGE_VIEW_TYPE_2D;
            for (uint32_t i = 0; i < _faces.size(); ++i)
            {
                info.subresourceRange = {aspect, 0, 1, i, 1};
                EX_ASSIGN(_faces[i], create());
            }
        }
        return {};
    }
} // namespace Eugenix::Vulkan
