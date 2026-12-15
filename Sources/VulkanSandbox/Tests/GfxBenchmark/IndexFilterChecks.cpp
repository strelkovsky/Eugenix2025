#include "IndexFilter.h"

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
    return failures ? 1 : 0;
}
