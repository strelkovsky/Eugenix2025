#include "../Render/Vulkan/DynamicUniformBuffer.h"

#include <cstdio>

namespace
{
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
    using namespace Eugenix::Vulkan;
    VkPhysicalDeviceLimits limits{};
    limits.minUniformBufferOffsetAlignment = 256;
    limits.maxUniformBufferRange = 512;

    DynamicUniformLayout layout;
    check(!layout.allocate(1), "Allocation before initialization");
    check(!layout.init(limits, 0), "Zero capacity");
    check(!layout.init(limits, VkDeviceSize(UINT32_MAX) + 1), "Capacity beyond 32-bit offsets");
    check(layout.init(limits, 576).has_value(), "Initialize frame slot");
    check(!layout.allocate(0) && !layout.allocate(513), "Invalid block size");
    check(layout.allocate(96) == 0u && layout.allocate(256) == 256u, "Mixed-size aligned slices");
    check(!layout.allocate(65), "No wrap into data already recorded");
    check(layout.allocate(64) == 512u, "Exact fit after failed allocation");
    const auto stats = layout.stats();
    check(stats.writes == 3 && stats.dataBytes == 416 && stats.paddingBytes == 160 &&
              stats.usedBytes() == stats.capacity,
          "Payload and padding account for the occupied bytes");

    layout.reset();
    check(!layout.stats().writes && !layout.stats().usedBytes() && layout.stats().capacity == 576 &&
              layout.stats().alignment == 256,
          "Reset retains the slot's capacity and alignment");
    check(layout.allocate(512) == 0u && layout.allocate(1) == 512u, "No extra gap after an aligned block");
    check(!layout.allocate(1) && layout.stats().usedBytes() == 513, "Padding alone exceeds capacity");

    limits.maxUniformBufferRange = UINT32_MAX;
    check(layout.init(limits, UINT32_MAX).has_value() && layout.allocate(UINT32_MAX - 1) == 0u &&
              !layout.allocate(1) && layout.stats().usedBytes() == UINT32_MAX - 1,
          "Aligning near the 32-bit limit cannot wrap the cursor");

    limits.minUniformBufferOffsetAlignment = 1;
    check(layout.init(limits, 3).has_value() && layout.allocate(1) == 0u && layout.allocate(2) == 1u &&
              layout.stats().paddingBytes == 0,
          "Byte alignment");
    limits.minUniformBufferOffsetAlignment = 0;
    check(!layout.init(limits, 128), "Zero alignment");

    return failures ? 1 : 0;
}
