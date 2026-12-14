#include "SandboxCommon/Camera/InertialCamera.h"
#include "SandboxCommon/Camera/LessonCamera.h"
#include "SandboxCommon/Camera/OGLDevController.h"
#include <cstdio>

namespace
{
    using namespace Eugenix;
    using glm::vec3;
    int failures{};

    void check(bool result, const char* message)
    {
        if (!result)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    bool near(vec3 a, vec3 b)
    {
        return glm::length(a - b) < 1.e-5f;
    }

    void checkPose()
    {
        Scene::Camera camera;
        check(near(camera.Forward(), {0, 0, -1}), "Engine default forward");
        camera.SetPosition({5, 5, 9});
        for (float yaw : {-120.f, -90.f, 0.f, 30.f, 175.f})
        {
            for (float pitch : {-89.f, -25.f, 0.f, 41.f, 89.f})
            {
                camera.SetAngles(yaw, pitch);
                const float y = glm::radians(yaw), p = glm::radians(pitch);
                const vec3 front(std::cos(y) * std::cos(p), std::sin(p), std::sin(y) * std::cos(p));
                const vec3 right = glm::normalize(glm::cross(front, vec3(0, 1, 0)));
                check(near(camera.Forward(), front) && near(camera.Right(), right) &&
                          near(camera.Up(), glm::cross(right, front)), "Original lesson basis");

                const auto view = camera.View();
                check(near(vec3(view * glm::vec4(camera.Position(), 1)), vec3(0)) &&
                          near(vec3(view * glm::vec4(front, 0)), {0, 0, -1}), "Right-handed view");
            }
        }

        camera.SetAngles(-90, 90);
        check(near(camera.Right(), {1, 0, 0}) && near(camera.Up(), {0, 0, 1}), "Vertical look direction");
        Scene::FirstPersonController controller;
        controller.Rotate(camera, 0, 2000);
        check(camera.Pitch() == 89, "Upper pitch limit");
        controller.Rotate(camera, 0, -2000);
        check(camera.Pitch() == -89, "Lower pitch limit");
    }

    void checkInput()
    {
        bool keys[GLFW_KEY_LAST + 1]{};
        bool buttons[GLFW_MOUSE_BUTTON_LAST + 1]{};
        Sandbox::LessonCamera lesson;
        check(near(lesson.getCameraDirection(), {1, 0, 0}), "Legacy yaw defaults to zero");
        keys[GLFW_KEY_W] = keys[GLFW_KEY_UP] = keys[GLFW_KEY_D] = true;
        keys[GLFW_KEY_LEFT_SHIFT] = keys[GLFW_KEY_SPACE] = true;
        lesson.keyControl(keys, .25f);
        check(near(lesson.getCameraPosition(), {2, 2, 2}), "Boost, diagonal movement and key aliases");
        lesson.mouseControl(buttons, 900, 0);
        check(near(lesson.getCameraDirection(), {1, 0, 0}), "Mouse button released");
        buttons[GLFW_MOUSE_BUTTON_RIGHT] = true;
        lesson.mouseControl(buttons, -900, 0);
        check(near(lesson.getCameraDirection(), {0, 0, -1}), "Right mouse look");

        Scene::Camera pose;
        Sandbox::OGLDevController controller;
        controller.ProcessMouse(pose, 500, 300);
        controller.ProcessMouse(pose, 530, 280);
        controller.ResetMouseTracking();
        controller.ProcessMouse(pose, 0, 0);
        check(pose.Yaw() == -87 && pose.Pitch() == 2, "Cursor reset after UI capture");
    }

    void checkInertia()
    {
        Sandbox::InertialCamera lesson;
        lesson.Reset();
        const auto& pose = lesson.Pose();
        const auto heading = glm::angleAxis(glm::radians(30.f), vec3(0, 1, 0));
        const auto tilt = glm::angleAxis(glm::radians(-20.f), vec3(1, 0, 0));
        check(lesson.Yaw() == 30 && near(pose.Forward(), heading * tilt * vec3(0, 0, -1)),
              "Lesson 55 quaternion convention");

        bool keys[GLFW_KEY_LAST + 1]{};
        bool buttons[GLFW_MOUSE_BUTTON_LAST + 1]{};
        keys[GLFW_KEY_W] = keys[GLFW_KEY_D] = true;
        lesson.Update(keys, buttons, 0, 0, 1);
        const auto velocity = glm::normalize(pose.Forward() + pose.Right()) * 1.8f;
        check(near(lesson.Velocity(), velocity) && near(pose.Position(), vec3(4, 3, 7) + velocity * .1f),
              "Normalized acceleration and delta time cap");
        keys[GLFW_KEY_W] = keys[GLFW_KEY_D] = false;
        buttons[GLFW_MOUSE_BUTTON_RIGHT] = true;
        lesson.Update(keys, buttons, 100, 100, .1f);
        check(near(lesson.Velocity(), velocity * std::exp(-.5f)) && lesson.Yaw() == 18 && pose.Pitch() == -8,
              "Damping and mouse signs");
        lesson.Reset();
        check(near(lesson.Velocity(), vec3(0)) && near(pose.Position(), {4, 3, 7}), "Reset clears inertia");
    }
} // namespace

int main()
{
    checkPose();
    checkInput();
    checkInertia();
    return failures ? 1 : 0;
}
