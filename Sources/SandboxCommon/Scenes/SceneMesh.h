#pragma once

#include "Engine/Geometry/Primitives.h"
#include "Engine/Render/RenderQueue.h"

namespace Eugenix::Sandbox::Scenes
{
    enum class BoundingVolume
    {
        Box,
        Sphere
    };

    // Missing or incomplete bounds must never make an object disappear.
    inline void SubmitMesh(Render::RenderQueue& queue, const Render::RenderItem& item,
                           const std::optional<Geometry::MeshBounds>& bounds,
                           BoundingVolume volume = BoundingVolume::Box)
    {
        if (!bounds)
            queue.Submit(item);
        else if (volume == BoundingVolume::Sphere)
            queue.SubmitBounded(item, bounds->sphere);
        else
            queue.SubmitBounded(item, bounds->box);
    }

    // One immutable CPU mesh per primitive, shared by upload and visibility checks.
    struct SceneMesh
    {
        Geometry::Result data;
        std::optional<Geometry::MeshBounds> bounds = data ? data->Bounds() : std::nullopt;
    };

    inline const SceneMesh& DeferredCube()
    {
        static const SceneMesh cube{Geometry::CreateBox(2, 2, 2)};
        return cube;
    }

    inline const SceneMesh& PBRSphereMesh()
    {
        static const SceneMesh sphere{Geometry::CreateSphere(48, 32, 1.f)};
        return sphere;
    }
} // namespace Eugenix::Sandbox::Scenes
