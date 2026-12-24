#pragma once

#include "CameraInput.h"
#include <cmath>

namespace Eugenix::Sandbox
{
    // OGLDev 55 measures positive yaw around +Y from -Z. The engine measures it from +X.
    class InertialCamera
    {
    public:
        void Reset()
        {
            _camera = Scene::Camera({4, 3, 7}, -120.0f, -20.0f);
            _velocity = glm::vec3(0);
        }

        void Update(const bool* keys, const bool* buttons, float mouseX, float mouseY, float deltaTime)
        {
            if (buttons[GLFW_MOUSE_BUTTON_RIGHT])
                _controller.Rotate(_camera, mouseX, mouseY);

            auto input = ReadWASD(keys);
            input.up = float(keys[GLFW_KEY_E]) - float(keys[GLFW_KEY_Q]);
            const auto direction = Scene::FirstPersonController::Direction(_camera, input);
            const float dt = std::clamp(deltaTime, 0.0f, 0.1f);
            if (glm::dot(direction, direction) > 0.0f)
                _velocity += glm::normalize(direction) * acceleration * dt;
            else
                _velocity *= std::exp(-damping * dt);

            const float limit = maxSpeed * (keys[GLFW_KEY_LEFT_SHIFT] ? boost : 1.0f);
            const float speed = glm::length(_velocity);
            if (speed > limit)
                _velocity *= limit / speed;

            _camera.SetPosition(_camera.Position() + _velocity * dt);
        }

        Scene::Camera& Pose() { return _camera; }
        const Scene::Camera& Pose() const { return _camera; }
        glm::vec3 Velocity() const { return _velocity; }
        float Yaw() const { return -90.0f - _camera.Yaw(); }

        float acceleration{18.0f};
        float damping{5.0f};
        float maxSpeed{4.0f};
        float boost{3.0f};

    private:
        Scene::Camera _camera;
        Scene::FirstPersonController _controller{.sensitivity = 0.12f};
        glm::vec3 _velocity{0};
    };
} // namespace Eugenix::Sandbox
