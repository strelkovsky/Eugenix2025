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
    changed.images[12] = key.images[0];
    check(!cache.find(changed), "Local shadow atlas");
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
    // All keys below share a hash bucket. A different sampler or layout still requires a new row.
    PersistentDescriptorCache persistent(3);
    auto compare = key;
    compare.images[0].sampler = token<VkSampler>(8);
    auto general = key;
    general.images[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    persistent.begin();
    const auto first = persistent.resolve(key, 0, 0);
    (*first.samplers)[0] = 4;
    const auto second = persistent.resolve(compare, 1, 256);
    const auto third = persistent.resolve(general, 2, 512);
    check(!first.resources && !first.uniform && !second.resources && !third.resources &&
              first.row != second.row && first.row != third.row && second.row != third.row,
          "Colliding rows are pinned for the recording");

    persistent.begin();
    const auto reordered = persistent.resolve(compare, 0, 0);
    const auto moved = persistent.resolve(key, 1, 768);
    check(reordered.resources && reordered.uniform && reordered.row == second.row,
          "Material follows its resources, UBO follows the draw");
    check(moved.resources && !moved.uniform && moved.row == first.row && (*moved.samplers)[0] == 4,
          "A dynamic offset changes only the uniform descriptor");
    auto mip = key;
    mip.images[7] = {VK_NULL_HANDLE, token<VkImageView>(9), VK_IMAGE_LAYOUT_GENERAL};
    const auto replaced = persistent.resolve(mip, 2, 512);
    check(!replaced.resources && replaced.uniform && replaced.row == third.row,
          "Replace only an unreferenced row when the cache is full");

    persistent.begin();
    auto rotated = key;
    rotated.buffers[0].buffer = token<VkBuffer>(10);
    check(!persistent.resolve(rotated, 0, 0).uniform, "Frame buffer rotation");
    rotated.buffers[0].range = 64;
    persistent.begin();
    const auto resized = persistent.resolve(rotated, 0, 0);
    check(resized.resources && !resized.uniform, "Changed UBO range");
    rotated.buffers[1] = {token<VkBuffer>(11), 0, 128};
    check(!persistent.resolve(rotated, 1, 768).resources, "Additional storage buffer");
    rotated.buffers[1].offset = 128;
    check(!persistent.resolve(rotated, 2, 512).resources, "Storage buffer offset");

    persistent.invalidate();
    persistent.begin();
    const auto recycled = persistent.resolve(rotated, 2, 512);
    check(!recycled.resources && !recycled.uniform, "Recycled handles after resource destruction");
    return failures ? 1 : 0;
}
