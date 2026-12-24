#pragma once

#include "Engine/Scene/FirstPersonController.h"
#include <GLFW/glfw3.h>

namespace Eugenix::Sandbox
{
    // Compatibility surface for the original lessons. The engine receives axes, not key codes.
    class LessonCamera
    {
    public:
        LessonCamera() : LessonCamera({0, 0, 0}, {0, 1, 0}, 0, 0, 2, 0.1f) {}

        LessonCamera(glm::vec3 position, glm::vec3 worldUp, float yaw, float pitch,
                     float moveSpeed, float sensitivity)
            : _camera(position, yaw, pitch, worldUp), _controller{moveSpeed, sensitivity}
        {
        }

        void keyControl(const bool* keys, float deltaTime)
        {
            const Scene::Movement movement{
                float(keys[GLFW_KEY_W] || keys[GLFW_KEY_UP]) - float(keys[GLFW_KEY_S] || keys[GLFW_KEY_DOWN]),
                float(keys[GLFW_KEY_D] || keys[GLFW_KEY_RIGHT]) - float(keys[GLFW_KEY_A] || keys[GLFW_KEY_LEFT]),
                float(keys[GLFW_KEY_E] || keys[GLFW_KEY_SPACE]) - float(keys[GLFW_KEY_Q])
            };
            _controller.Move(_camera, movement, deltaTime, keys[GLFW_KEY_LEFT_SHIFT]);
        }

        void mouseControl(const bool* buttons, float deltaX, float deltaY)
        {
            if (buttons[GLFW_MOUSE_BUTTON_RIGHT])
                _controller.Rotate(_camera, deltaX, deltaY);
        }

        Scene::Camera& Pose() { return _camera; }
        glm::vec3 getCameraPosition() const { return _camera.Position(); }
        glm::vec3 getCameraDirection() const { return _camera.Forward(); }
        glm::mat4 CalculateViewMatrix() const { return _camera.View(); }

    private:
        Scene::Camera _camera;
        Scene::FirstPersonController _controller;
    };
} // namespace Eugenix::Sandbox
