#pragma once

#include "Texture.h"
#include "Engine/Geometry/MeshLod.h"
#include "Engine/Math/Bounds.h"
#include <span>

namespace Eugenix::Vulkan
{
    // Mirrors the glTF push constant block used by both the color and shadow passes.
    struct alignas(16) MaterialFactors
    {
        glm::vec4 baseColor{1.f};
        glm::vec4 emissionCutoff{}; // Linear emissive RGB, alpha cutoff (-1 for opaque).
        glm::vec4 surface{1.f}; // Roughness, metallic, normal scale, AO strength.
        glm::uvec4 flags{0u}; // X: double sided, Y bits: normal, relief, leaf thickness, terrain, splat, streaming, biome foliage, water. Z: alpha blend.
    };
    static_assert(sizeof(MaterialFactors) == 64);

    struct SceneMaterial
    {
        Texture *albedo{}, *normal{}, *properties{}, *emission{};
        bool foliage{}, glass{}, doubleSided{};
        float roughnessScale = 1.f;
        bool window{}, pavement{};
        Texture* depthMap{};
        float reliefMetres{};
        bool opaqueAlbedo{}; // Derived from the uploaded texture, never cached with geometry.
        Texture* occlusion{};
        MaterialFactors factors;

        bool transparent() const
        {
            return factors.flags.z != 0;
        }
    };

    struct ScenePart
    {
        uint32_t material, first, count;
        Math::BoundingBox bounds;
        uint32_t primitiveStart{}, primitiveCount{1};
        Geometry::MeshLods lods{};
        Math::BoundingSphere sphere{};
    };

    // Non-owning view of one world-space index buffer. Each group covers a contiguous
    // run of primitives with the same material. A primitive references itself.
    struct RenderScene
    {
        std::span<const ScenePart> primitives, groups;
        std::span<const SceneMaterial> materials;
        float windMargin{};

        Math::BoundingBox sweptBox(const ScenePart& part) const
        {
            auto box = part.bounds;
            if (materials[part.material].foliage)
                box.extents += glm::vec3(windMargin);
            return box;
        }

        // Preserve the queue sort origin when only the visibility test changes.
        void withFrustumBounds(const ScenePart& part, bool useSphere, const auto& visit) const
        {
            if (useSphere)
            {
                auto sphere = part.sphere;
                if (materials[part.material].foliage)
                    sphere.radius += windMargin;
                visit(sphere);
            }
            else
                visit(sweptBox(part));
        }
    };

    struct SceneView
    {
        glm::mat4 stableVP;
        glm::vec3 eye;
        float focalPixels{}, pixelBudget{};
        bool sphereLod{}, sphereFrustum{}, byMaterial{};

        float lodDistance(const ScenePart& part) const
        {
            if (sphereLod)
            {
                const auto& sphere = part.sphere;
                return std::max(glm::length(eye - sphere.center) - sphere.radius, 0.f);
            }
            const auto& box = part.bounds;
            return glm::length(glm::max(glm::abs(eye - box.center) - box.extents, glm::vec3(0)));
        }
    };

    struct SceneDrawStats
    {
        uint32_t triangles{}, draws{}, visibleTriangles{};
        std::array<uint32_t, 1 + std::tuple_size_v<Geometry::MeshLods>> levels{};
    };
} // namespace Eugenix::Vulkan
