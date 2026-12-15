#include "RenderStats.h"
#include "Render/Vulkan/CommandState.h"
#include "Render/Vulkan/GpuTimestamps.h"

namespace
{
    using namespace Eugenix::Vulkan;

    // Null handles are dummy keys. These checks record no Vulkan commands.
    constexpr bool checkStateCache()
    {
        CommandState state;
        if (!state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) ||
            !state.pipeline(VK_PIPELINE_BIND_POINT_COMPUTE, {}) ||
            state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) ||
            state.pipeline(VK_PIPELINE_BIND_POINT_COMPUTE, {}))
            return false;

        if (!state.vertex(0, {}, 0) || !state.vertex(1, {}, 0) || state.vertex(0, {}, 0) ||
            !state.vertex(0, {}, 64) || state.vertex(1, {}, 0))
            return false;

        if (!state.index({}, 0, VK_INDEX_TYPE_UINT16) || state.index({}, 0, VK_INDEX_TYPE_UINT16) ||
            !state.index({}, 0, VK_INDEX_TYPE_UINT32) || !state.index({}, 8, VK_INDEX_TYPE_UINT32))
            return false;

        const auto& counts = state.stats;
        if (counts.pipeline.issued != 2 || counts.pipeline.skipped != 2 ||
            counts.vertex.issued != 3 || counts.vertex.skipped != 2 ||
            counts.index.issued != 3 || counts.index.skipped != 1)
            return false;

        state = {};
        return state.vertex(0, {}, 64) && state.index({}, 8, VK_INDEX_TYPE_UINT32) &&
               state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) && !state.stats.pipeline.skipped;
    }

    constexpr bool checkBindingChanges()
    {
        Eugenix::Render::BindingCache<uint32_t> slot;
        Eugenix::Render::BindCount count;
        return slot.Update(0, true, count) && slot.Update(3, true, count) &&
               !slot.Update(3, true, count) && slot.Update(3, false, count) &&
               slot.Update(7, false, count) && slot.Update(3, true, count) &&
               count.issued == 5 && count.skipped == 1;
    }

    static_assert(checkStateCache());
    static_assert(checkBindingChanges());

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
