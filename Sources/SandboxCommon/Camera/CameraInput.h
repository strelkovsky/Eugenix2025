#pragma once

#include "Engine/Scene/FirstPersonController.h"
#include <GLFW/glfw3.h>

namespace Eugenix::Sandbox
{
    inline Scene::Movement ReadWASD(const bool* keys)
    {
        return {float(keys[GLFW_KEY_W]) - float(keys[GLFW_KEY_S]),
                float(keys[GLFW_KEY_D]) - float(keys[GLFW_KEY_A])};
    }

    inline Scene::Movement ReadWASD(GLFWwindow* window)
    {
        return {float(glfwGetKey(window, GLFW_KEY_W) - glfwGetKey(window, GLFW_KEY_S)),
                float(glfwGetKey(window, GLFW_KEY_D) - glfwGetKey(window, GLFW_KEY_A))};
    }

    // Absolute cursor events need a fresh reference after the UI releases the mouse.
    class MouseLook
    {
    public:
        void Reset()
        {
            _firstMouse = true;
        }

        void Update(Scene::Camera& camera, const Scene::FirstPersonController& controller, double x, double y)
        {
            if (!_firstMouse)
                controller.Rotate(camera, float(x - _lastX), float(_lastY - y));

            _lastX = x;
            _lastY = y;
            _firstMouse = false;
        }

    private:
        double _lastX{}, _lastY{};
        bool _firstMouse{true};
    };
} // namespace Eugenix::Sandbox
