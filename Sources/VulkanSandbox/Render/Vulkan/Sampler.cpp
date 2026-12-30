#include "Sampler.h"

#include "DeviceInfo.h"
#include "Texture.h"

#include <algorithm>
#include <cmath>

namespace Eugenix::Vulkan
{
    SamplerDesc SamplerDesc::linear(bool repeat, float anisotropy)
    {
        SamplerDesc desc;
        if (repeat)
            desc.u = desc.v = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        desc.anisotropy = anisotropy;
        return desc;
    }

    SamplerDesc SamplerDesc::nearest(bool repeat)
    {
        SamplerDesc desc;
        desc.filter = VK_FILTER_NEAREST;
        desc.mipmap = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        if (repeat)
            desc.u = desc.v = desc.w = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        return desc;
    }

    SamplerDesc SamplerDesc::preview(VkFilter filter)
    {
        auto desc = nearest();
        desc.filter = filter;
        desc.maxLod = 0.f;
        return desc;
    }

    Status SamplerCache::init(const VulkanDeviceInfo& vk)
    {
        if (_device || !vk.device)
            return fail(ErrorKind::InvalidState, "Invalid sampler cache initialization");
        _device = vk.device;
        _allocator = vk.allocator;
        _limit = vk.enabled.enableSamplerAnisotropy ? vk.properties.limits.maxSamplerAnisotropy : 1.f;
        return {};
    }

    void SamplerCache::reset()
    {
        for (const auto& entry : _entries)
            vkDestroySampler(_device, entry.handle, _allocator);
        _entries.clear();
        _device = {};
        _allocator = nullptr;
        _limit = 1.f;
    }

    Result<VkSampler> SamplerCache::get(SamplerDesc desc, VkSamplerCreateInfo* description)
    {
        if (!_device || !std::isfinite(desc.anisotropy) || !std::isfinite(desc.minLod) ||
            !std::isfinite(desc.maxLod) || desc.minLod > desc.maxLod)
            return fail(ErrorKind::InvalidState, "Invalid sampler cache or LOD range");

        desc.anisotropy = std::clamp(desc.anisotropy, 1.f, _limit);
        auto it = std::ranges::find(_entries, desc, &Entry::key);
        if (it == _entries.end())
        {
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.magFilter = info.minFilter = desc.filter;
            info.mipmapMode = desc.mipmap;
            info.addressModeU = desc.u;
            info.addressModeV = desc.v;
            info.addressModeW = desc.w;
            info.anisotropyEnable = desc.anisotropy > 1.f;
            info.maxAnisotropy = desc.anisotropy;
            info.compareEnable = desc.compare;
            if (desc.compare)
            {
                info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
                info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            }
            info.minLod = desc.minLod;
            info.maxLod = desc.maxLod;

            VkSampler handle{};
            EX_TRY(checkResult(vkCreateSampler(_device, &info, _allocator, &handle), "vkCreateSampler"));
            it = _entries.insert(it, {desc, handle, info});
        }
        if (description)
            *description = it->info;
        return it->handle;
    }

    Status TextureSamplers::init(SamplerCache& cache, float requestedAnisotropy)
    {
        auto panorama = SamplerDesc::linear();
        panorama.u = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        auto shadow = SamplerDesc::nearest();
        shadow.u = shadow.v = shadow.w = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        shadow.compare = true;

        const std::array<SamplerDesc, Count> presets{
            SamplerDesc::linear(), SamplerDesc::linear(true), panorama, SamplerDesc::nearest(),
            SamplerDesc::nearest(true), shadow, SamplerDesc::linear(true, requestedAnisotropy)};
        for (uint32_t slot = 0; slot < Count; ++slot)
            EX_ASSIGN(handles[slot], cache.get(presets[slot], &descriptions[slot]));
        return {};
    }

    VkSampler TextureSamplers::select(const Texture& texture, bool compare, VkSampler material) const
    {
        if (texture.format == VK_FORMAT_D32_SFLOAT)
            return handles[compare ? Shadow : Nearest];
        if (texture.nearest)
            return handles[texture.repeat ? NearestRepeat : Nearest];
        if (texture.panorama)
            return handles[Panorama];
        if (material)
            return material;
        return handles[texture.repeat ? Repeat : Clamp];
    }
} // namespace Eugenix::Vulkan
