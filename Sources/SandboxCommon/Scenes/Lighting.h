#pragma once

#include "Object.h"
#include "SceneMesh.h"
#include "Engine/Render/RenderQueue.h"

#include <algorithm>
#include <cmath>

namespace Eugenix::Sandbox::Scenes
{
    inline auto GridLandmarks(float blueHeight)
    {
        return std::array{Box({0, 0.5f, 0}, glm::vec3(1), {0.90f, 0.50f, 0.22f}),
                          Box({2, blueHeight, -2}, glm::vec3(1), {0.25f, 0.65f, 0.85f}),
                          Box({-2, 0.5f, -3}, glm::vec3(1), {0.48f, 0.75f, 0.34f})};
    }

    inline Object LightingFloor()
    {
        return Box({0, -0.05f, 0}, {6, 0.05f, 6}, glm::vec3(1));
    }

    inline auto AdvancedLighting(glm::vec3 lightPosition)
    {
        return std::array{LightingFloor(), Lamp(lightPosition, 0.075f)};
    }

    inline const auto& GammaCorrection()
    {
        static const std::array objects{LightingFloor(), Lamp({-3, 0.7f, 0}, 0.07f),
                                        Lamp({-1, 0.7f, 0}, 0.07f), Lamp({1, 0.7f, 0}, 0.07f),
                                        Lamp({3, 0.7f, 0}, 0.07f)};
        return objects;
    }

    inline auto AntiAliasing(float angle, bool checker)
    {
        constexpr float roll = 0.22f;
        return std::array{
            Box({0, 0, 0}, glm::vec3(1.1f), {0.95f, 0.70f, 0.20f}, angle,
                checker ? Surface::Checker : Surface::Lit, roll),
            Box({-2, 0, -0.5f}, {0.08f, 2, 0.10f}, {0.30f, 0.85f, 0.98f}, -0.5f, Surface::Lit, roll),
            Box({2, 0, -0.5f}, {0.08f, 2, 0.10f}, {0.95f, 0.35f, 0.20f}, 0.4f, Surface::Lit, roll),
            Box({0, -1.6f, -0.3f}, {2.4f, 0.05f, 0.10f}, {0.80f, 0.90f, 1.0f}, 0.3f, Surface::Lit, roll)};
    }

    inline constexpr int pbrGridSide = 7;

    struct PBRSphere
    {
        glm::mat4 model;
        float metallic;
        float roughness;
    };

    inline const auto& PBRGrid()
    {
        static const auto grid = []
        {
            constexpr int side = pbrGridSide;
            constexpr float steps = float(side - 1);
            std::array<PBRSphere, side * side> spheres;
            for (int row = 0; row < side; ++row)
            {
                for (int column = 0; column < side; ++column)
                {
                    const glm::vec3 position((column - side / 2) * 2.0f, (row - side / 2) * 2.0f, 0.0f);
                    auto model = glm::translate(glm::mat4(1.0f), position);
                    model = glm::scale(model, glm::vec3(0.80f));
                    spheres[row * side + column] = {model, row / steps, std::max(column / steps, 0.05f)};
                }
            }
            return spheres;
        }();
        return grid;
    }

    inline void QueuePBRGrid(Render::RenderQueue& queue, glm::vec3 eye,
                             const Render::QueueFrustum& frustum = {})
    {
        const auto& grid = PBRGrid();
        const auto& bounds = PBRSphereMesh().bounds;
        queue.Begin(eye, grid.size(), Render::QueueSubmission::Direct, frustum);
        for (uint32_t i = 0; i < grid.size(); ++i)
        {
            // Spheres in one row share metallic. Roughness varies per sphere.
            SubmitMesh(queue, {.material = i / pbrGridSide, .model = grid[i].model, .dataIndex = i}, bounds,
                       BoundingVolume::Sphere);
        }
    }

    inline glm::vec3 PBRLightPosition(glm::vec3 origin, bool animate, float time)
    {
        return origin + glm::vec3(animate ? 3.0f * std::sin(time * 0.7f) : 0.0f, 0.0f, 0.0f);
    }
} // namespace Eugenix::Sandbox::Scenes
