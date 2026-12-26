#pragma once

#include <memory>
#include <vector>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // One entry per ordered image region in a single heap, or per independent
    // VkDeviceMemory allocation of a buffer set (each starting at offset zero).
    struct GraphHeapRegion
    {
        VkDeviceSize offset{}, bytes{}, alignment{1};
        bool operator==(const GraphHeapRegion&) const = default;
    };
    using GraphHeapLayout = std::vector<GraphHeapRegion>;
    using GraphHeapSnapshot = std::shared_ptr<const GraphHeapLayout>;
} // namespace Eugenix::Vulkan
