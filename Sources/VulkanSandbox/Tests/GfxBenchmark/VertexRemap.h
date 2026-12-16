#pragma once

#include "Packing.h"
#include "Engine/Assets/Assimp.h"
#include <expected>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class VertexRemap : uint32_t
    {
        Off,
        Exact,
        Packed
    };

    struct VertexRemapStats
    {
        uint32_t input{}, duplicates{}, unused{}, affected{};

        uint32_t output() const
        {
            return input - duplicates - unused;
        }
    };

    inline bool validAttributes(const Assets::MeshVertex& v)
    {
        return std::isfinite(glm::dot(glm::abs(v.normal), glm::vec3(1.f))) &&
               std::isfinite(v.uv.x) && std::isfinite(v.uv.y);
    }

    // One validated, nonempty Assimp primitive with local indices. Keep the CPU stream
    // in floats for simplification even when equality is defined by the GPU encoding.
    [[nodiscard]] inline std::expected<size_t, const char*> remapVertices(
        std::span<Assets::MeshVertex> vertices, std::span<uint32_t> indices, VertexRemap mode,
        VertexRemapStats& stats, const VertexCodec* grid = nullptr)
    {
        if (mode == VertexRemap::Off)
            return vertices.size();

        static_assert(sizeof(Assets::MeshVertex) == 8 * sizeof(float));
        const void* keys = vertices.data();
        size_t stride = sizeof(Assets::MeshVertex);
        std::vector<glm::uvec4> packed;
        if (mode == VertexRemap::Packed)
        {
            if (!grid)
                return std::unexpected("Missing Bistro vertex packing grid");

            packed.reserve(vertices.size());
            for (const auto& v : vertices)
            {
                // Positions were checked while computing the scene-wide grid.
                if (!validAttributes(v))
                    return std::unexpected("Non-finite Bistro vertex attribute");
                packed.push_back(grid->encode(v.position, v.normal, v.uv));
            }
            keys = packed.data();
            stride = sizeof(glm::uvec4);
        }

        std::vector<uint32_t> remap(vertices.size());
        const auto count = meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(),
                                                       keys, vertices.size(), stride);
        stats.input += uint32_t(vertices.size());
        // Avoid renumbering an already dense primitive just to change its first-use order.
        if (count == vertices.size())
            return count;

        const auto unused = uint32_t(std::ranges::count(remap, UINT32_MAX));
        stats.unused += unused;
        stats.duplicates += uint32_t(vertices.size() - count) - unused;
        ++stats.affected;

        meshopt_remapVertexBuffer(vertices.data(), vertices.data(), vertices.size(),
                                  sizeof(Assets::MeshVertex), remap.data());
        meshopt_remapIndexBuffer(indices.data(), indices.data(), indices.size(), remap.data());
        return count;
    }
} // namespace Eugenix::Vulkan::Tutorial::Bistro
