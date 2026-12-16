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

    // The compact task payload addresses geometry in 32-bit words, not bytes.
    constexpr bool canPackTaskPayload(size_t geometryWords, size_t groups)
    {
        return geometryWords <= (1u << 24) && groups <= (1u << 8);
    }

    // Counts word shared with Bistro.task and Bistro.mesh.
    inline constexpr uint32_t hasCone = 1u << 20;
    inline constexpr uint32_t shortReferences = 1u << 21;
    inline constexpr uint32_t snormCone = 1u << 22;
    inline constexpr uint32_t sphereCone = 1u << 23;

    struct ConeLayout
    {
        bool snorm{}, sphere{};

        constexpr uint32_t flags() const
        {
            return hasCone | (snorm ? snormCone : 0u) | (sphere ? sphereCone : 0u);
        }

        constexpr uint32_t floatWords() const { return sphere ? 8u : 7u; }
        constexpr uint32_t words() const { return floatWords() - (snorm ? 3u : 0u); }
    };

    inline uint32_t appendCone(std::vector<uint32_t>& words, const meshopt_Bounds& bounds, ConeLayout layout)
    {
        if (!(bounds.cone_cutoff >= 0.f && bounds.cone_cutoff < 1.f))
            return 0;

        // Use the sphere computed from the same positions as the cone, including vertex quantization.
        const auto& origin = layout.sphere ? bounds.center : bounds.cone_apex;
        for (float v : origin)
            words.push_back(std::bit_cast<uint32_t>(v));
        if (layout.sphere)
            words.push_back(std::bit_cast<uint32_t>(bounds.radius));
        if (layout.snorm)
        {
            // meshoptimizer rounds the cutoff up to cover the quantization error in the axis.
            const auto byte = [](signed char v) { return uint32_t(uint8_t(v)); };
            const auto& axis = bounds.cone_axis_s8;
            words.push_back(byte(axis[0]) | (byte(axis[1]) << 8) | (byte(axis[2]) << 16) |
                            (byte(bounds.cone_cutoff_s8) << 24));
        }
        else
        {
            for (float v : bounds.cone_axis)
                words.push_back(std::bit_cast<uint32_t>(v));
            words.push_back(std::bit_cast<uint32_t>(bounds.cone_cutoff));
        }
        return layout.flags();
    }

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
