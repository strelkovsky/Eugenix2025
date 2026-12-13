#include "RenderStats.h"
#include "Render/Vulkan/GpuTimestamps.h"

namespace
{
    using namespace Eugenix::Vulkan;

    constexpr RenderStats indirectFrame()
    {
        RenderStats stats;
        ++stats.drawCalls;
        stats.geometry(36, 1, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        stats.geometry(18, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        stats.draw(3);
        return stats;
    }

    static_assert(indirectFrame().drawCalls == 2);
    static_assert(indirectFrame().draws == 3);
    static_assert(indirectFrame().instances == 4);
    static_assert(indirectFrame().triangles == 25);

    constexpr RenderStats nonListFrame()
    {
        RenderStats stats;
        stats.draw(12, 3, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY);
        stats.draw(4, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        stats.draw(2, 1, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        stats.draw(12, 1, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST);
        stats.draw(90, 1, VK_PRIMITIVE_TOPOLOGY_POINT_LIST);
        stats.bindSet(4, 1);
        stats.bindSet(0, 2);
        return stats;
    }

    static_assert(nonListFrame().triangles == 10);
    static_assert(nonListFrame().descriptorSets == 2);
    static_assert(nonListFrame().sampledImages == 4);
    static_assert(nonListFrame().uniformBuffers == 3);

    // Non-unit timestampPeriod, wraparound and high bits outside timestampValidBits.
    static_assert(GpuTimestamps::milliseconds(0, 2'000'000, 64, 0.5) == 1.0);
    static_assert(GpuTimestamps::milliseconds(UINT64_MAX - 1, 2, 64, 250'000) == 1.0);
    static_assert(GpuTimestamps::milliseconds(0xFFFFFFFE, 0x200000002, 32, 250'000) == 1.0);
}
