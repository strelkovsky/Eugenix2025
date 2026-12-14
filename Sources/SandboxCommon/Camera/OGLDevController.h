#pragma once

#include "CameraInput.h"

namespace Eugenix::Sandbox
{
    class OGLDevController
    {
    public:
        void ResetMouseTracking()
        {
            _mouse.Reset();
        }

        void ProcessKeyboard(GLFWwindow* window, Scene::Camera& camera, float deltaTime) const
        {
            _controller.Move(camera, ReadWASD(window), deltaTime);

            // Early OGLDev lessons use Q to rise and E to descend along world Y.
            const float up = float(glfwGetKey(window, GLFW_KEY_Q) - glfwGetKey(window, GLFW_KEY_E));
            const float distance = up * _controller.speed * deltaTime;
            camera.SetPosition(camera.Position() + glm::vec3(0, distance, 0));
        }

        void ProcessMouse(Scene::Camera& camera, double x, double y)
        {
            _mouse.Update(camera, _controller, x, y);
        }

    private:
        Scene::FirstPersonController _controller{.speed = 3.0f};
        MouseLook _mouse;
    };
} // namespace Eugenix::Sandbox
