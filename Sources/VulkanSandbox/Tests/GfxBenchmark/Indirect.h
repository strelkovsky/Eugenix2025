#pragma once

#include "Bistro.h"
#include "Measurement.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class Submission
    {
        Direct,
        Mdi,
        Compact
    };

    constexpr const char* submissionName(Submission mode)
    {
        switch (mode)
        {
        case Submission::Compact:
            return "compact";
        case Submission::Mdi:
            return "mdi";
        default:
            return "direct";
        }
    }

    // Match the std140 camera and std430 storage buffers in BistroCull.comp.
    struct alignas(16) CullCamera
    {
        Math::Frustum::Planes planes{};
        vec4 eyeFocal{};
        float pixelBudget{};
        uint32_t culling{}, byMaterial{};
    };

    struct alignas(16) CullGroup
    {
        vec4 center, extents;
        uvec4 range;
    };

    struct alignas(16) CullPrimitive
    {
        vec4 centerError1, extentsError2;
        uvec4 first, count;
    };

    static_assert(sizeof(CullCamera) == 128 && offsetof(CullCamera, pixelBudget) == 112);
    static_assert(sizeof(CullGroup) == 48 && sizeof(CullPrimitive) == 64);
    static_assert(sizeof(VkDrawIndexedIndirectCommand) == 20);

    inline CullPrimitive describePrimitive(const Part& p)
    {
        const auto& [a, b] = p.lods;
        return {{p.bounds.center, a.error},
                {p.bounds.extents, b.error},
                {p.first, a.first, b.first, 0},
                {p.count, a.count, b.count, 0}};
    }

    // Owned buffers stay in Renderer::buffers. Each frame slot is reused only after its fence.
    struct IndirectFrame
    {
        Buffer *commands{}, *counters{};
        std::span<const GroupSummary> results;
        bool pending{}, byMaterial{}, compact{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
