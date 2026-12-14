#pragma once

#include "Object.h"

namespace Eugenix::Sandbox::Scenes
{
    inline Object RoomFloor(glm::vec3 color)
    {
        return Box({0, -1.15f, 0}, {5, 0.15f, 5}, color);
    }

    inline Object BackWall(glm::vec3 color)
    {
        return Box({0, 1.2f, -4.8f}, {5, 2.2f, 0.15f}, color);
    }

    inline Object LeftWall(glm::vec3 color)
    {
        return Box({-4.8f, 1.2f, 0}, {0.15f, 2.2f, 5}, color);
    }

    inline auto SSAORoom(float time)
    {
        return std::array{RoomFloor({0.64f, 0.67f, 0.70f}),
                          BackWall({0.48f, 0.53f, 0.61f}),
                          LeftWall({0.46f, 0.52f, 0.58f}),
                          Box({-1.3f, -0.25f, -1}, {0.7f, 0.75f, 0.7f}, {0.85f, 0.43f, 0.17f}, time * 0.4f),
                          Box({1.2f, -0.45f, 0.2f}, glm::vec3(0.55f), {0.20f, 0.53f, 0.82f}, 0.3f),
                          Box({0, -0.7f, 1.8f}, glm::vec3(0.3f), {0.40f, 0.75f, 0.30f}, 0.2f)};
    }

    inline auto MakeHDRRoom(float floor, float walls, float lampSize)
    {
        return std::array{RoomFloor(glm::vec3(floor)),
                          BackWall(glm::vec3(walls)),
                          LeftWall(glm::vec3(walls)),
                          Box({-1.3f, -0.25f, -1}, {0.7f, 0.75f, 0.7f}, {0.60f, 0.26f, 0.10f}),
                          Box({1.2f, -0.45f, 0.2f}, glm::vec3(0.55f), {0.12f, 0.32f, 0.65f}),
                          Lamp({-2.2f, 1.5f, 1.4f}, lampSize, {1.0f, 0.35f, 0.18f}),
                          Lamp({2.2f, 1.7f, -1.5f}, lampSize, {0.18f, 0.40f, 1.0f}),
                          Lamp({0, 3.2f, 0}, lampSize, {1.0f, 0.90f, 0.68f})};
    }

    inline const auto& HDRRoom()
    {
        static const auto room = MakeHDRRoom(0.65f, 0.55f, 0.12f);
        return room;
    }

    inline const auto& BloomRoom()
    {
        static const auto room = MakeHDRRoom(0.35f, 0.32f, 0.22f);
        return room;
    }
} // namespace Eugenix::Sandbox::Scenes
