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

    enum class LodGeneration
    {
        Independent,
        Progressive
    };

    // Per-component weights for the normal (XYZ) and texture coordinates (UV).
    struct LodWeights
    {
        float normal = .1f;
        float uv = 1.f;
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

    // All levels share the original vertices. Only progressive LODs reuse the previous index list.
    // The callback consumes local indices immediately, before the scratch buffer is reused.
    template <class Vertex>
    [[nodiscard]] std::expected<void, const char*> GenerateLods(
        std::span<const Vertex> vertices, std::span<const uint32_t> indices, bool optimizeCache, auto emit,
        LodErrorMode mode = LodErrorMode::Standard, LodGeneration generation = LodGeneration::Independent,
        LodWeights weights = {})
    {
        static_assert(offsetof(Vertex, position) == 0 && sizeof(Vertex) <= 256 && sizeof(Vertex) % 4 == 0);
        static_assert(offsetof(Vertex, uv) == offsetof(Vertex, normal) + 3 * sizeof(float));

        if (!std::isfinite(weights.normal) || weights.normal < 0.f ||
            !std::isfinite(weights.uv) || weights.uv < 0.f)
            return std::unexpected("Invalid LOD attribute weights");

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

        const bool progressive = generation == LodGeneration::Progressive;
        // Sparse input can have a smaller extent at each step. Request absolute errors
        // so every step uses the same LOD0 budget and errors stay in world units.
        if (progressive)
            options |= meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute;
        const float limit = progressive ? .05f * scale : .05f;

        const float channels[] = {weights.normal, weights.normal, weights.normal, weights.uv, weights.uv};
        const size_t channelCount = weights.uv > 0.f ? std::size(channels) : 3;
        std::vector<uint32_t> scratch(indices.size());
        auto input = indices;
        size_t previous = indices.size();
        float accumulated = 0.f;
        for (size_t i = 0; i < MeshLods{}.size(); ++i)
        {
            const size_t triangles = previous / 3;
            const size_t target = progressive ? (triangles * 3 / 5) * 3 : ((indices.size() / 3) >> (i + 1)) * 3;
            if (!target)
                break;
            float error{};
            const auto count = meshopt_simplifyWithAttributes(
                scratch.data(), input.data(), input.size(), positions, vertices.size(), sizeof(Vertex),
                &vertices.front().normal.x, sizeof(Vertex), channels, channelCount, nullptr, target,
                limit, options, &error);
            // Keep a useful partial reduction even when topology prevents reaching 60%.
            const bool tooClose = progressive ? count * 100ull >= previous * 85ull
                                              : count > previous - previous / 10;
            if (!count || tooClose || !std::isfinite(error))
                break;
            accumulated = progressive ? std::max(accumulated * 1.5f, error) : error * scale;
            if (!std::isfinite(accumulated))
                break;
            if (optimizeCache)
                meshopt_optimizeVertexCache(scratch.data(), scratch.data(), count, vertices.size());
            const auto level = std::span<const uint32_t>(scratch.data(), count);
            emit(i, level, accumulated);
            previous = count;
            if (progressive)
                input = level; // meshoptimizer supports in-place simplification on subsequent steps.
            else if (count > target)
                break;
        }
        return {};
    }
} // namespace Eugenix::Geometry
