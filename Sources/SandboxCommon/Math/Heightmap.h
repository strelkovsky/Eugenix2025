#pragma once

#include "Engine/Geometry/Primitives.h"
#include "Engine/Geometry/TangentSpace.h"
#include <cmath>

namespace Eugenix::Sandbox::Heightmap
{
    inline constexpr int GridSize = 97;

    inline float SampleHeight(float x, float z)
    {
        return 2.4f * std::exp(-(x * x + z * z) / 80.0f) +
               0.45f * std::sin(x * 0.55f) * std::cos(z * 0.45f) +
               0.12f * std::sin(x * 1.7f + z * 1.2f);
    }

    inline Geometry::Result CreateTerrain()
    {
        constexpr float extent = 15.0f;
        constexpr float step = 2.0f * extent / (GridSize - 1);
        Geometry::MeshData mesh;
        mesh.vertices.reserve(GridSize * GridSize);
        mesh.indices.reserve((GridSize - 1) * (GridSize - 1) * 6);

        // Rows follow +Z so that the wireframe keeps the diagonal from LearnOpenGL.
        for (int z = 0; z < GridSize; ++z)
        {
            for (int x = 0; x < GridSize; ++x)
            {
                const float px = -extent + x * step;
                const float pz = -extent + z * step;
                const float dx = (SampleHeight(px + step, pz) - SampleHeight(px - step, pz)) / (2 * step);
                const float dz = (SampleHeight(px, pz + step) - SampleHeight(px, pz - step)) / (2 * step);
                const auto normal = glm::normalize(glm::vec3(-dx, 1, -dz));
                const auto tangent = Geometry::CalculateTangentBasis(normal, {1, dx, 0}, {0, dz, 1});
                mesh.vertices.push_back({{px, SampleHeight(px, pz), pz}, normal,
                                         glm::vec2(x, z) / float(GridSize - 1), tangent});

                if (x + 1 < GridSize && z + 1 < GridSize)
                {
                    const uint32_t a = z * GridSize + x;
                    const uint32_t b = a + GridSize;
                    mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }
        }
        return mesh;
    }
} // namespace Eugenix::Sandbox::Heightmap
