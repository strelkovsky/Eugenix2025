#pragma once

#include "Bistro.h"
#include "Measurement.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class Submission
    {
        Direct,
        Mdi,
        Compact,
        Bindless,
        HiZ,
        Temporal,
        Meshlets,
        MeshShader,
        TaskShader
    };

    constexpr const char* submissionName(Submission mode)
    {
        switch (mode)
        {
        case Submission::TaskShader:
            return "taskshader";
        case Submission::MeshShader:
            return "meshshader";
        case Submission::Meshlets:
            return "meshlets";
        case Submission::Temporal:
            return "temporal";
        case Submission::HiZ:
            return "hiz";
        case Submission::Bindless:
            return "bindless";
        case Submission::Compact:
            return "compact";
        case Submission::Mdi:
            return "mdi";
        default:
            return "direct";
        }
    }

    struct alignas(16) GpuMaterial
    {
        uvec4 maps;
        vec4 flags;
    };
    static_assert(sizeof(GpuMaterial) == 32 && offsetof(GpuMaterial, flags) == 16);

    inline vec4 materialFlags(const Material& m)
    {
        // flags.x bit 0 is foliage, bit 1 selects normal Z reconstruction per material.
        const bool bc5 = m.normal && m.normal->format == VK_FORMAT_BC5_UNORM_BLOCK;
        // The fragment shader resolves pavement (-1) and windows (2) before packing glass into one bit.
        const float surface = m.pavement ? -1.f : m.window ? 2.f : float(m.glass);
        // The fourth slot is shared exclusively by emission (+1) or depth (-metres).
        const float detail = m.depthMap ? -m.reliefMetres : float(m.emission != nullptr);
        return vec4(float(m.foliage) + (bc5 ? 2.f : 0.f), surface, detail,
                    m.properties ? m.roughnessScale : 0.f);
    }

    // Match the std140 camera and std430 storage buffers in BistroCull.comp.
    struct alignas(16) CullCamera
    {
        Math::Frustum::Planes planes{};
        vec4 eyeFocal{};
        float pixelBudget{};
        uint32_t culling{}, byMaterial{}, historyValid{}; // Culling: 0 off, 1 box, 2 sphere, 3 symmetric sphere.
        alignas(16) mat4 vp{1};
        alignas(16) ivec2 viewport{};
        int32_t hizMode{};
        uint32_t sphereLod{};
        alignas(8) vec2 clipRange{};
        uint32_t hizBounds{}; // 0 box, 1 sphere, 2 hybrid.
        uint32_t occlusionScope{}, parentBase{}, parentCount{};
        alignas(8) vec2 sideScale{};
        float windMargin{};
    };

    struct alignas(16) CullGroup
    {
        vec4 center, extents; // Material extents.w marks foliage for the camera pass.
        uvec4 range; // Parent entries store LOD counts, foliage flag and current Hi-Z result.
        vec4 sphere{}; // Material groups and meshlet parents.
    };

    struct alignas(16) CullPrimitive
    {
        vec4 centerError1, extentsError2;
        uvec4 first, count; // first.w stores GPU visibility history across frame slots.
        vec4 sphere;
    };

    static_assert(sizeof(CullCamera) == 256 && offsetof(CullCamera, windMargin) == 240 && offsetof(CullCamera, vp) == 128);
    static_assert(offsetof(CullCamera, historyValid) == 124);
    static_assert(offsetof(CullCamera, viewport) == 192 && offsetof(CullCamera, hizMode) == 200);
    static_assert(offsetof(CullCamera, sphereLod) == 204);
    static_assert(offsetof(CullCamera, clipRange) == 208 && offsetof(CullCamera, hizBounds) == 216);
    static_assert(offsetof(CullCamera, occlusionScope) == 220 && offsetof(CullCamera, parentBase) == 224 &&
                  offsetof(CullCamera, parentCount) == 228 && offsetof(CullCamera, sideScale) == 232);
    static_assert(sizeof(CullGroup) == 64 && offsetof(CullGroup, sphere) == 48);
    static_assert(sizeof(CullPrimitive) == 80 && offsetof(CullPrimitive, sphere) == 64);
    static_assert(sizeof(VkDrawIndexedIndirectCommand) == 20);

    inline CullPrimitive describePrimitive(const Part& p)
    {
        const auto& [a, b] = p.lods;
        return {{p.bounds.center, a.error},
                {p.bounds.extents, b.error},
                {p.first, a.first, b.first, 0},
                {p.count, a.count, b.count, 0},
                {p.sphere.center, p.sphere.radius}};
    }

    // Command buffers may come from the frame's transient pool. Mapped counters
    // stay in Renderer::buffers. Each frame slot is reused only after its fence.
    struct IndirectFrame
    {
        Buffer *commands{}, *counters{}, *gathered{};
        std::span<const GroupSummary> results;
        Buffer *occluders{}, *earlyCounters{};
        std::span<const GroupSummary> earlyResults;
        Buffer* meshCounters{};
        std::span<const MeshCounters> meshResults;
        uint32_t meshQueryCount{};
        CullLayout profile{};
        bool triangleStats{};
        bool taskShader{};
        bool pending{}, byMaterial{}, compact{}, hiz{}, temporal{}, meshlets{}, meshShader{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
