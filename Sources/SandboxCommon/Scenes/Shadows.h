#pragma once

#include "Rooms.h"

namespace Eugenix::Sandbox::Scenes
{
    inline auto PCFScene(float time)
    {
        return std::array{RoomFloor({0.56f, 0.61f, 0.68f}),
                          Box({-0.8f, 0.1f, 0}, {0.7f, 1.1f, 0.7f}, {0.82f, 0.38f, 0.15f}, time * 0.5f),
                          Box({1.6f, -0.45f, -1.5f}, {0.48f, 0.55f, 0.48f}, {0.16f, 0.50f, 0.78f}, 0.35f),
                          Box({0.8f, -0.65f, 1.8f}, {0.32f, 0.35f, 0.32f}, {0.44f, 0.72f, 0.32f}, 0.1f)};
    }

    inline const auto& PointShadowRoom()
    {
        static const std::array objects{
            RoomFloor({0.56f, 0.61f, 0.66f}), BackWall({0.48f, 0.55f, 0.63f}),
            Box({-1.9f, -0.15f, -1.1f}, {0.6f, 0.85f, 0.6f}, {0.84f, 0.35f, 0.12f}, 0.3f),
            Box({1.8f, -0.35f, -1.3f}, {0.6f, 0.65f, 0.6f}, {0.15f, 0.48f, 0.8f}, -0.2f),
            Box({0, -0.55f, 2.3f}, glm::vec3(0.45f), {0.35f, 0.72f, 0.25f}, 0.4f)};
        return objects;
    }

    inline auto PointShadowMarker(glm::vec3 position)
    {
        return std::array{Lamp(position, 0.10f, {1.0f, 0.8f, 0.3f})};
    }

    inline auto DirectionalShadowScene(float angle)
    {
        return std::array{Box({0, -1.15f, 0}, {9, 0.15f, 7}, {0.57f, 0.62f, 0.68f}),
                          Box({-3.5f, 0, -1}, {0.6f, 1, 0.6f}, {0.88f, 0.38f, 0.14f}, angle),
                          Box({0, -0.25f, 0}, glm::vec3(0.75f), {0.18f, 0.51f, 0.83f}, 0.3f),
                          Box({3.5f, -0.45f, -1.6f}, {0.5f, 0.55f, 0.5f}, {0.42f, 0.74f, 0.30f}, 0.1f),
                          Box({2, -0.65f, 3}, {0.3f, 0.35f, 0.3f}, {0.74f, 0.40f, 0.72f}, 0.5f)};
    }

    inline auto CascadedShadowScene(float angle)
    {
        return std::array{Box({0, -1.15f, -18}, {10, 0.15f, 37}, {0.57f, 0.62f, 0.68f}),
                          Box({-2, -0.05f, 6}, {0.6f, 0.95f, 0.6f}, {0.9f, 0.38f, 0.16f}, angle),
                          Box({2, -0.2f, 1}, {0.65f, 0.8f, 0.65f}, {0.25f, 0.57f, 0.87f}, 0.3f),
                          Box({-2, -0.1f, -6}, {0.7f, 0.9f, 0.7f}, {0.38f, 0.78f, 0.25f}, 0.2f),
                          Box({2, -0.15f, -15}, {0.7f, 0.85f, 0.7f}, {0.85f, 0.47f, 0.18f}, 0.6f),
                          Box({-2, 0, -26}, {0.9f, 1, 0.9f}, {0.28f, 0.62f, 0.85f}, 0.2f),
                          Box({2, 0.2f, -38}, {1, 1.2f, 1}, {0.62f, 0.4f, 0.82f}, 0.4f)};
    }

    inline const auto& ProjectorScene()
    {
        static const std::array objects{
            RoomFloor(glm::vec3(0.70f)), Box({0, 1.4f, -4.1f}, {5, 2.6f, 0.15f}, glm::vec3(0.78f)),
            Box({-0.8f, -0.15f, -1.25f}, {0.8f, 0.85f, 0.65f}, {0.82f, 0.68f, 0.55f}),
            Box({1.4f, -0.45f, -2.35f}, glm::vec3(0.55f), {0.50f, 0.72f, 0.85f})};
        return objects;
    }

    // Shadow mapping changes face culling between the floor and the cubes.
    struct ShadowScene
    {
        std::array<Object, 1> floor;
        std::array<Object, 3> cubes;
    };

    inline ShadowScene ShadowMapping(float angle)
    {
        return {{Box({0, -1.1f, 0}, {6, 0.1f, 6}, {0.62f, 0.59f, 0.52f})},
                {Box({-1.7f, -0.25f, 0}, {0.65f, 0.75f, 0.65f}, {0.80f, 0.32f, 0.12f}, angle),
                 Box({0.6f, -0.4f, -1.5f}, glm::vec3(0.6f), {0.14f, 0.48f, 0.80f}, 0.4f),
                 Box({1.5f, -0.5f, 1.5f}, glm::vec3(0.5f), {0.25f, 0.73f, 0.38f}, 0.2f)}};
    }
} // namespace Eugenix::Sandbox::Scenes
