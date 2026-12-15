#pragma once

#include "Engine/Render/RenderQueueStats.h"
#include "Engine/Render/BindingCache.h"
#include "Render/Vulkan/DynamicUniformBuffer.h"
#include <cstdint>
#include <optional>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // Timings include the overlay. Counters describe only commands issued by the sample.
    struct RenderStats
    {
        Render::RenderQueueStats queue;
        double cpuMs{};
        std::optional<double> gpuMs;
        uint32_t drawCalls{}, draws{}, dispatches{}, passes{};
        uint64_t triangles{}, instances{};
        Render::BindingStats bindings;
        DynamicUniformStats dynamicUniforms;
        bool descriptorCacheEnabled = true;
        uint32_t setAllocations{}, setUpdates{}, setHits{}, skippedSetBinds{};
        uint32_t descriptorSets{}, sampledImages{}, uniformBuffers{};

        // Count input primitives before geometry or tessellation shaders. No primitive restart.
        constexpr void geometry(uint32_t count, uint32_t copies, VkPrimitiveTopology topology)
        {
            ++draws;
            instances += copies;
            uint32_t primitives{};
            switch (topology)
            {
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
                primitives = count / 3;
                break;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY:
                primitives = count / 6;
                break;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN:
                primitives = count > 2 ? count - 2 : 0;
                break;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY:
                primitives = count >= 6 ? count / 2 - 2 : 0;
                break;
            default:
                break;
            }
            triangles += uint64_t(primitives) * copies;
        }

        constexpr void draw(uint32_t count, uint32_t copies = 1,
                            VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST)
        {
            ++drawCalls;
            geometry(count, copies, topology);
        }

        constexpr void bindSet(uint32_t textures, uint32_t uniforms)
        {
            ++descriptorSets;
            sampledImages += textures;
            uniformBuffers += uniforms;
        }
    };
} // namespace Eugenix::Vulkan
