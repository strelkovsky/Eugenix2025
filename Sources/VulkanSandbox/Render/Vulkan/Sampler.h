#pragma once

#include "Result.h"

#include <array>
#include <vector>

namespace Eugenix::Vulkan
{
    struct VulkanDeviceInfo;
    class Texture;

    struct SamplerDesc
    {
        VkFilter filter = VK_FILTER_LINEAR;
        VkSamplerMipmapMode mipmap = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        VkSamplerAddressMode u = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        VkSamplerAddressMode v = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        VkSamplerAddressMode w = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        float anisotropy = 1.f;
        float minLod{}, maxLod = VK_LOD_CLAMP_NONE;
        bool compare{};

        bool operator==(const SamplerDesc&) const = default;

        static SamplerDesc linear(bool repeat = false, float anisotropy = 1.f);
        static SamplerDesc nearest(bool repeat = false);
        static SamplerDesc preview(VkFilter filter);
    };

    // The sample owns the cache. All descriptor sets and heaps borrow its handles.
    class SamplerCache
    {
      public:
        SamplerCache() = default;
        SamplerCache(const SamplerCache&) = delete;
        SamplerCache& operator=(const SamplerCache&) = delete;
        ~SamplerCache() { reset(); }

        Status init(const VulkanDeviceInfo& vk);
        void reset();
        float maxAnisotropy() const { return _limit; }
        size_t size() const { return _entries.size(); }
        [[nodiscard]] Result<VkSampler> get(SamplerDesc desc, VkSamplerCreateInfo* description = nullptr);

      private:
        struct Entry
        {
            SamplerDesc key;
            VkSampler handle;
            VkSamplerCreateInfo info;
        };
        std::vector<Entry> _entries;
        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        float _limit = 1.f;
    };

    // Slot order is shared with the descriptor heap mapping.
    struct TextureSamplers
    {
        enum Slot : uint32_t { Clamp, Repeat, Panorama, Nearest, NearestRepeat, Shadow, Material, Count };
        std::array<VkSampler, Count> handles{};
        std::array<VkSamplerCreateInfo, Count> descriptions{};

        Status init(SamplerCache& cache, float requestedAnisotropy);
        VkSampler operator[](Slot slot) const { return handles[slot]; }
        VkSampler select(const Texture& texture, bool compare, VkSampler material = {}) const;
    };
} // namespace Eugenix::Vulkan
