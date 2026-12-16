#pragma once

#include <glm/glm.hpp>
#include <meshoptimizer.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One world-space grid for every material and LOD keeps coincident vertices together.
    // The integer vertex input and std430 paths share decodePosition/Normal/UV in Bistro.glsl.
    struct VertexCodec
    {
        static constexpr uint32_t bias = (1u << 20) - 1;
        glm::vec3 step{1.f};

        explicit VertexCodec(glm::vec3 maxAbs)
        {
            for (int i = 0; i < 3; ++i)
                if (maxAbs[i] > 0)
                    step[i] = std::max(maxAbs[i] / float(bias), std::numeric_limits<float>::min());
        }

        // Round off ten mantissa bits but preserve the exponent for tiled coordinates.
        static uint32_t packUV(float value)
        {
            const uint32_t bits = std::bit_cast<uint32_t>(value);
            const uint32_t rounded = (bits + 512u) & ~1023u;
            return (rounded & 0x7f800000u) == 0x7f800000u ? bits & ~1023u : rounded;
        }

        static glm::vec2 fold(glm::vec2 n)
        {
            return {(1.f - std::abs(n.y)) * (n.x < 0.f ? -1.f : 1.f),
                    (1.f - std::abs(n.x)) * (n.y < 0.f ? -1.f : 1.f)};
        }

        glm::uvec3 positionKey(glm::vec3 position) const
        {
            return glm::uvec3(glm::clamp(glm::round(position / step), -float(bias), float(bias)) + float(bias));
        }

        glm::uvec4 encode(glm::vec3 position, glm::vec3 normal, glm::vec2 uv) const
        {
            const auto q = positionKey(position);
            // X and Y use the low 21 bits. Z spans the next 10 and 11 bits respectively.
            glm::uvec4 v(q.x | ((q.z & 1023u) << 21), q.y | ((q.z >> 10) << 21), packUV(uv.x), packUV(uv.y));
            const float length = glm::dot(glm::abs(normal), glm::vec3(1.f));
            if (length == 0.f)
                v.x |= 0x80000000u;
            else
            {
                auto p = glm::vec2(normal) / length;
                if (normal.z < 0.f)
                    p = fold(p);
                const auto oct = glm::uvec2(glm::round(glm::clamp(p, -1.f, 1.f) * 511.5f + 511.5f));
                v.z |= oct.x;
                v.w |= oct.y;
            }
            return v;
        }

        glm::vec3 position(glm::uvec4 v) const
        {
            const auto z = ((v.x >> 21) & 1023u) | ((v.y >> 21) << 10);
            return (glm::vec3(v.x & 0x1fffffu, v.y & 0x1fffffu, z) - float(bias)) * step;
        }
    };
    static_assert(sizeof(glm::uvec4) == 16);

    // Flags below bit 21 are shared with Bistro.task. References only use the short form
    // when the base plus the rounded-up delta array is smaller than the absolute IDs.
    inline constexpr uint32_t shortReferences = 1u << 21;

    inline bool appendReferences(std::vector<uint32_t>& words, std::span<const uint32_t> ids, uint32_t low,
                                 bool compact)
    {
        if (compact && ids.size() >= 4)
        {
            const auto [first, last] = std::ranges::minmax(ids);
            if (last - first <= UINT16_MAX)
            {
                words.push_back(low + first);
                for (size_t i = 0; i < ids.size(); i += 2)
                {
                    uint32_t pair = ids[i] - first;
                    if (i + 1 < ids.size())
                        pair |= (ids[i + 1] - first) << 16;
                    words.push_back(pair);
                }
                return true;
            }
        }
        for (auto id : ids)
            words.push_back(low + id);
        return false;
    }

    inline void appendTriangles(std::vector<uint32_t>& words, std::span<const unsigned char> indices,
                                bool compact)
    {
        // Keep only the final word padded in compact mode, preserving the original winding.
        const size_t stride = compact ? 4 : 3;
        for (size_t i = 0; i < indices.size(); i += stride)
        {
            uint32_t word = 0;
            for (size_t j = 0; j < stride && i + j < indices.size(); ++j)
                word |= uint32_t(indices[i + j]) << (8 * j);
            words.push_back(word);
        }
    }

    enum class MeshletOrder
    {
        Scan,
        Level1
    };

    // The two spans are disposable slices of the builder's scratch arrays.
    inline bool appendMeshletPayload(std::vector<uint32_t>& words, std::span<uint32_t> ids,
                                     std::span<unsigned char> indices, uint32_t low, bool compact,
                                     MeshletOrder order)
    {
        if (order == MeshletOrder::Level1)
            meshopt_optimizeMeshletLevel(ids.data(), ids.size(), indices.data(), indices.size() / 3, 1);

        const bool narrow = appendReferences(words, ids, low, compact);
        appendTriangles(words, indices, compact);
        return narrow;
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
