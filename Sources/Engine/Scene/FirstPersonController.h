#pragma once

#include "Camera.h"
#include <algorithm>

namespace Eugenix::Scene
{
    struct Movement
    {
        float forward{};
        float right{};
        float up{};
    };

    struct FirstPersonController
    {
        float speed{2.0f};
        float sensitivity{0.1f};
        float boost{4.0f};
        float pitchLimit{89.0f};

        void Rotate(Camera& camera, float deltaX, float deltaY) const
        {
            const float yaw = camera.Yaw() + deltaX * sensitivity;
            const float pitch = camera.Pitch() + deltaY * sensitivity;
            camera.SetAngles(yaw, std::clamp(pitch, -pitchLimit, pitchLimit));
        }

        // Keep independent axis speeds. The inertial lesson normalizes before accelerating.
        static glm::vec3 Direction(const Camera& camera, Movement input)
        {
            return camera.Forward() * input.forward + camera.Right() * input.right + camera.Up() * input.up;
        }

        void Move(Camera& camera, Movement input, float deltaTime, bool fast = false) const
        {
            const float distance = speed * deltaTime * (fast ? boost : 1.0f);
            camera.SetPosition(camera.Position() + Direction(camera, input) * distance);
        }
    };
} // namespace Eugenix::Scene
