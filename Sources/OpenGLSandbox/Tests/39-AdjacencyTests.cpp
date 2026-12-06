#include <cassert>
#include <stdexcept>
#include <vector>

#include "Render/Utils/TriangleAdjacency.h"

using Eugenix::Render::Utils::BuildTriangleAdjacency;

int main()
{
    // The last vertex duplicates the first, as happens at UV/normal seams.
    const std::vector<glm::vec3> p = {{0,0,0}, {1,0,0}, {0,1,0}, {0,0,1}, {0,0,0}};
    const std::vector<uint32_t> faces = {0,2,1, 4,1,3, 0,3,2, 1,2,3};
    const std::vector<uint32_t> expected = {
        0,3,2,3,1,3, 4,2,1,2,3,2,
        0,1,3,1,2,1, 1,0,2,0,3,4
    };
    assert(BuildTriangleAdjacency(p, faces) == expected);

    const auto rejects = [&](const std::vector<uint32_t>& indices) {
        try { BuildTriangleAdjacency(p, indices); }
        catch (const std::exception&) { return true; }
        return false;
    };
    assert(rejects({0, 2, 1})); // boundary
    assert(rejects({0,2,1, 4,3,1, 0,3,2, 1,2,3})); // inconsistent winding
    assert(rejects({0,0,1})); // degenerate
    assert(rejects({0,2,9})); // invalid index
    assert(rejects({0,2,1, 4,1,3, 0,3,2, 1,2,3, 0,2,1})); // non-manifold
}
