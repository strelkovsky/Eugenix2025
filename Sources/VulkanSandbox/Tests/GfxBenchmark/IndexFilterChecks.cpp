#include "IndexFilter.h"
#include "VertexRemap.h"

#include <algorithm>
#include <array>
#include <cstdio>

int main()
{
    using namespace Eugenix::Vulkan::Tutorial::Bistro;
    using Vertex = Eugenix::Assets::MeshVertex;
    const std::array vertices{
        Vertex{{0, 0, 0}, {0, 0, 1}, {0, 0}},
        Vertex{{1, 0, 0}, {0, 0, 1}, {1, 0}},
        Vertex{{0, 1, 0}, {0, 0, 1}, {0, 1}},
        Vertex{{0, 0, 0}, {0, 0, 1}, {1, 1}},  // UV seam
        Vertex{{0, 0, 0}, {0, 0, -1}, {0, 0}}, // different normal
        Vertex{{0, 0, 0}, {0, 0, 1}, {0, 0}},  // identical attributes, different ID
    };
    constexpr std::array<uint32_t, 24> source{
        0, 1, 2, 1, 2, 0, 0, 2, 1, 3, 1, 2, 4, 1, 2, 5, 1, 2, 0, 0, 1, 0, 3, 2};
    int failures = 0;
    auto check = [&](bool passed, const char* message)
    {
        if (!passed)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    };

    auto indices = source;
    IndexFilterStats stats{};
    check(filterIndices(vertices, indices, IndexFilter::Off, stats) == source.size() && indices == source &&
              !stats.removed() && !stats.affected,
          "Disabled filtering changed the source");

    const auto exact = filterIndices(vertices, indices, IndexFilter::Exact, stats);
    constexpr std::array<uint32_t, 12> full{0, 1, 2, 0, 2, 1, 3, 1, 2, 4, 1, 2};
    check(exact == full.size() && std::ranges::equal(std::span(indices).first(exact), full) &&
              stats.duplicates == 2 && stats.degenerate == 2 && stats.affected == 1 && !stats.empty,
          "Exact filtering lost seams, winding or triangle order");

    indices = source;
    stats = {};
    const auto positions = filterIndices(vertices, indices, IndexFilter::Position, stats);
    constexpr std::array<uint32_t, 6> oriented{0, 1, 2, 0, 2, 1};
    check(positions == oriented.size() && std::ranges::equal(std::span(indices).first(positions), oriented) &&
              stats.duplicates == 4 && stats.degenerate == 2 && stats.affected == 1 && !stats.empty,
          "Position filtering did not preserve the first face in each winding");

    std::array<uint32_t, 3> other{0, 1, 2};
    check(filterIndices(vertices, other, IndexFilter::Position, stats) == 3 && stats.affected == 1,
          "Duplicate state leaked across primitives");
    std::array<uint32_t, 3> collapsed{1, 3, 0};
    check(!filterIndices(vertices, collapsed, IndexFilter::Exact, stats) && stats.empty == 1 &&
              stats.affected == 2 && stats.degenerate == 3,
          "Fully degenerate primitive was retained");
    const VertexCodec grid(glm::vec3(1.f));
    auto close = vertices;
    close[3].position.x = grid.step.x * .25f;
    std::array<uint32_t, 9> rounded{0, 1, 2, 3, 1, 2, 0, 3, 1};
    stats = {};
    check(filterIndices(close, rounded, IndexFilter::Position, stats) == 9,
          "Unpacked positions were rounded");
    check(filterIndices(close, rounded, IndexFilter::Position, stats, &grid) == 3 && stats.duplicates == 1 &&
              stats.degenerate == 1,
          "Packed filter did not use the GPU position grid");
    VertexRemapStats remap{};
    auto stream = vertices;
    indices = source;
    check(remapVertices(stream, indices, VertexRemap::Off, remap) == vertices.size() &&
              indices == source && !remap.input,
          "Disabled remap changed the primitive");
    check(remapVertices(stream, indices, VertexRemap::Exact, remap) == 5 &&
              remap.input == 6 && remap.duplicates == 1 && !remap.unused && remap.affected == 1,
          "Exact remap failed to merge just the complete duplicate");
    for (size_t i = 0; i < indices.size(); ++i)
    {
        const auto& original = vertices[source[i]];
        check(indices[i] < 5 && stream[indices[i]].position == original.position &&
                  stream[indices[i]].normal == original.normal && stream[indices[i]].uv == original.uv,
              "Exact remap changed winding or crossed a seam");
    }

    stream = vertices;
    stream[5].position.x = grid.step.x * .25f;
    stream[5].normal.x = .00001f;
    indices = source;
    remap = {};
    check(remapVertices(stream, indices, VertexRemap::Exact, remap, &grid) == 6 && indices == source,
          "Exact remap rounded a vertex or changed a dense primitive");
    check(!remapVertices(stream, indices, VertexRemap::Packed, remap),
          "Packed remap accepted a missing grid");
    const auto key = [&](const Vertex& v) { return grid.encode(v.position, v.normal, v.uv); };
    const auto original = stream;
    check(remapVertices(stream, indices, VertexRemap::Packed, remap, &grid) == 5 &&
              remap.input == 12 && remap.output() == 11 && remap.duplicates == 1 && remap.affected == 1,
          "Packed remap missed a duplicate or lost accumulated stats");
    for (size_t i = 0; i < indices.size(); ++i)
        check(indices[i] < 5 && key(stream[indices[i]]) == key(original[source[i]]),
              "Packed remap changed the encoded GPU stream");

    stream = vertices;
    std::array<uint32_t, 6> sparse{5, 2, 1, 0, 1, 2};
    remap = {};
    check(remapVertices(stream, sparse, VertexRemap::Exact, remap) == 3 &&
              remap.duplicates == 1 && remap.unused == 2 && remap.output() == 3 &&
              sparse == std::array<uint32_t, 6>{0, 1, 2, 0, 2, 1},
          "Unused vertices counted as duplicates or first-use order lost");
    stream[1].uv.x = std::numeric_limits<float>::infinity();
    check(!remapVertices(stream, sparse, VertexRemap::Packed, remap, &grid),
          "Packed remap accepted non-finite UVs");
    return failures ? 1 : 0;
}
