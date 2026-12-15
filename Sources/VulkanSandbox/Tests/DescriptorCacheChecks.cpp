#include "Tutorials/DescriptorCache.h"

#include <cstdint>
#include <cstdio>
#include <type_traits>

namespace
{
    // Opaque tokens only. These tests require no Vulkan device.
    template <class Handle> Handle token(std::uintptr_t value)
    {
        if constexpr (std::is_pointer_v<Handle>)
            return reinterpret_cast<Handle>(value);
        else
            return static_cast<Handle>(value);
    }

    int failures{};
    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }
} // namespace

int main()
{
    using namespace Eugenix::Vulkan::Tutorial;
    DescriptorCache cache;
    DescriptorKey key;
    key.buffers[0] = {token<VkBuffer>(1), 0, 256};
    key.images[0] = {token<VkSampler>(2), token<VkImageView>(3), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const auto a = token<VkDescriptorSet>(4);
    const auto b = token<VkDescriptorSet>(5);
    check(!cache.find(key), "Cold cache");
    cache.insert(key, a);

    auto changed = key;
    changed.buffers[0].range = 64;
    check(!cache.find(changed), "UBO range");
    cache.insert(changed, b);
    check(cache.find(changed) == b && cache.find(key) == a, "Non-consecutive reuse");
    changed = key;
    changed.buffers[0].buffer = token<VkBuffer>(6);
    check(!cache.find(changed), "Rotated backing buffer");
    changed = key;
    changed.buffers[5] = key.buffers[0];
    check(!cache.find(changed), "Optional camera");
    changed = key;
    changed.buffers[2].offset = 128;
    check(!cache.find(changed), "Static storage offset");
    changed = key;
    changed.images[0].sampler = token<VkSampler>(7);
    check(!cache.find(changed), "Compare or filtering sampler");
    changed = key;
    changed.images[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    check(!cache.find(changed), "Image layout");
    changed = key;
    changed.images[7].imageView = token<VkImageView>(8);
    check(!cache.find(changed), "Storage mip view");
    changed = key;
    changed.images[11] = key.images[0];
    check(!cache.find(changed), "Last texture table element");

    constexpr auto graphics = VK_PIPELINE_BIND_POINT_GRAPHICS;
    constexpr auto compute = VK_PIPELINE_BIND_POINT_COMPUTE;
    check(cache.bind(graphics, a, 0) && !cache.bind(graphics, a, 0), "Same set and offset");
    check(cache.bind(graphics, a, 256) && cache.bind(compute, a, 256), "Dynamic offset and bind point");
    check(!cache.bind(graphics, a, 256) && cache.bind(graphics, b, 256) && !cache.bind(compute, a, 256),
          "Independent graphics and compute state");
    cache.reset();
    check(!cache.find(key) && cache.bind(graphics, b, 256) && cache.bind(compute, a, 256),
          "Reset before pool reuse");
    return failures ? 1 : 0;
}
