#pragma once

#include <meshoptimizer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace Eugenix::Geometry
{
    struct LodRange
    {
        uint32_t first{}, count{};
        float error{}; // Estimated deviation in the same units as the positions.
    };

    using MeshLods = std::array<LodRange, 2>;

    enum class LodErrorMode
    {
        Standard,
        Clamped
    };

    // Returns 0 for the original mesh. The caller supplies distance to the closest point of its bounds.
    inline unsigned SelectLod(const MeshLods& lods, float distance, float focalPixels, float pixelBudget)
    {
        if (!(distance > 0 && focalPixels > 0 && pixelBudget > 0))
            return 0;
        for (unsigned i = unsigned(lods.size()); i > 0; --i)
        {
            const auto& level = lods[i - 1];
            if (level.count && level.error * focalPixels <= pixelBudget * distance)
                return i;
        }
        return 0;
    }

    // Generate independent index lists from LOD0. All levels share the original vertices.
    // The callback consumes local indices immediately, before the scratch buffer is reused.
    template <class Vertex>
    [[nodiscard]] std::expected<void, const char*> GenerateLods(
        std::span<const Vertex> vertices, std::span<const uint32_t> indices, bool optimizeCache, auto emit,
        LodErrorMode mode = LodErrorMode::Standard)
    {
        static_assert(offsetof(Vertex, position) == 0 && sizeof(Vertex) <= 256 && sizeof(Vertex) % 4 == 0);
        static_assert(offsetof(Vertex, uv) == offsetof(Vertex, normal) + 3 * sizeof(float));

        if (vertices.empty() || vertices.size() > UINT32_MAX || indices.empty() ||
            indices.size() > UINT32_MAX || indices.size() % 3)
            return std::unexpected("Invalid LOD triangle list");
        for (auto index : indices)
            if (index >= vertices.size())
                return std::unexpected("LOD index out of bounds");

        if (indices.size() < 128 * 3)
            return {};
        const auto* positions = &vertices.front().position.x;
        const float scale = meshopt_simplifyScale(positions, vertices.size(), sizeof(Vertex));
        if (!(scale > 0 && std::isfinite(scale)))
            return {};

        // Clamp the attribute contribution during edge ranking, not the reported LOD error.
        unsigned options = meshopt_SimplifyLockBorder;
        if (mode == LodErrorMode::Clamped)
            options |= meshopt_SimplifyErrorClamped;

        constexpr float weights[] = {.1f, .1f, .1f, 1.f, 1.f}; // Normals and UVs.
        std::vector<uint32_t> scratch(indices.size());
        size_t previous = indices.size();
        for (size_t i = 0; i < MeshLods{}.size(); ++i)
        {
            const size_t target = ((indices.size() / 3) >> (i + 1)) * 3;
            float error{};
            const auto count = meshopt_simplifyWithAttributes(
                scratch.data(), indices.data(), indices.size(), positions, vertices.size(), sizeof(Vertex),
                &vertices.front().normal.x, sizeof(Vertex), weights, std::size(weights), nullptr, target,
                .05f, options, &error);
            // Topology and seams can prevent reaching the target. Avoid storing near duplicates.
            if (!count || count > previous - previous / 10 || !std::isfinite(error))
                break;
            if (optimizeCache)
                meshopt_optimizeVertexCache(scratch.data(), scratch.data(), count, vertices.size());
            emit(i, std::span<const uint32_t>(scratch.data(), count), error * scale);
            previous = count;
            if (count > target)
                break;
        }
        return {};
    }
} // namespace Eugenix::Geometry
