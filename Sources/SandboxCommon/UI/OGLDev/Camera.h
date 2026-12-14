#pragma once

#include "SandboxCommon/Camera/LessonCamera.h"
#include "SandboxCommon/Camera/InertialCamera.h"
#include <glm/glm.hpp>
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace Eugenix::Sandbox::UI
{
    struct TweakUISettings
    {
        glm::vec3 rotation{10, 25, 0};
        glm::vec3 objectColor{0.20f, 0.58f, 0.85f};
        glm::vec3 lightColor{1, 1, 1};
        glm::vec3 lightPosition{3, 4, 5};
        float speed{0.2f};
        float ambient{0.15f};
        float diffuse{1.5f};
        float attenuation{0.02f};
        int selectedMesh{};
        bool autoRotate{true};
    };

    template <class Mesh, std::size_t Count>
    inline void DrawTweakUI(TweakUISettings& settings, LessonCamera& camera, float& autoAngle,
                            const std::array<Mesh, Count>& shapes)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(400, 575), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 48: scene controls");
        const char* meshes[] = {"Cube", "Sphere", "Pyramid", "Capsule", "Plane", "Sprite"};
        static_assert(IM_ARRAYSIZE(meshes) == Count);
        settings.selectedMesh = std::clamp(settings.selectedMesh, 0, IM_ARRAYSIZE(meshes) - 1);
        ImGui::Combo("Mesh", &settings.selectedMesh, meshes, IM_ARRAYSIZE(meshes));
        for (int i = 0; i < IM_ARRAYSIZE(meshes); ++i)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + i), false))
                settings.selectedMesh = i;
        ImGui::Text("Keys 1-6   %u triangles", shapes[settings.selectedMesh].count / 3);
        ImGui::Separator();
        ImGui::TextUnformatted("Object");
        ImGui::ColorEdit3("Object color", &settings.objectColor.x);
        ImGui::SliderFloat3("Rotation (degrees)", &settings.rotation.x, -180.0f, 180.0f);
        ImGui::Checkbox("Auto rotate", &settings.autoRotate);
        ImGui::SliderFloat("Speed (turns/sec)", &settings.speed, 0.0f, 2.0f, "%.2f");
        if (ImGui::Button("Reset object"))
        {
            settings.rotation = glm::vec3(0);
            autoAngle = 0;
            settings.autoRotate = false;
        }
        ImGui::Separator();
        ImGui::TextUnformatted("Point light");
        ImGui::ColorEdit3("Light color", &settings.lightColor.x);
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -6.0f, 6.0f);
        ImGui::SliderFloat("Ambient", &settings.ambient, 0.0f, 1.0f);
        ImGui::SliderFloat("Diffuse intensity", &settings.diffuse, 0.0f, 3.0f);
        ImGui::SliderFloat("Attenuation", &settings.attenuation, 0.0f, 0.3f);
        ImGui::Separator();
        ImGui::TextUnformatted("Camera");
        auto position = camera.getCameraPosition();
        const auto direction = camera.getCameraDirection();
        if (ImGui::DragFloat3("Camera position", &position.x, 0.05f))
        {
            const float yaw = glm::degrees(std::atan2(direction.z, direction.x));
            const float pitch = glm::degrees(std::asin(glm::clamp(direction.y, -1.0f, 1.0f)));
            camera = LessonCamera(position, glm::vec3(0, 1, 0), yaw, pitch, 3.0f, 0.12f);
        }
        ImGui::Text("Direction: %.2f %.2f %.2f", direction.x, direction.y, direction.z);
        if (ImGui::Button("Reset camera"))
            camera = LessonCamera({0, 0, 7}, {0, 1, 0}, -90, 0, 3.0f, 0.12f);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct InertialCameraSettings
    {
        float fieldOfView{45.0f};
    };

    inline void DrawInertialCamera(InertialCameraSettings& settings, InertialCamera& camera)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 335.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 55: GLM Camera");

        const auto& pose = camera.Pose();
        const auto position = pose.Position();
        const auto forward = pose.Forward();
        const auto right = pose.Right();
        const auto up = pose.Up();
        ImGui::Text("Position: %.2f  %.2f  %.2f", position.x, position.y, position.z);
        ImGui::Text("Forward:  %.2f  %.2f  %.2f", forward.x, forward.y, forward.z);
        ImGui::Text("Right:    %.2f  %.2f  %.2f", right.x, right.y, right.z);
        ImGui::Text("Up:       %.2f  %.2f  %.2f", up.x, up.y, up.z);
        ImGui::Text("Yaw: %.1f  Pitch: %.1f  Speed: %.2f", camera.Yaw(), pose.Pitch(),
                    glm::length(camera.Velocity()));
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Acceleration", &camera.acceleration, 1.0f, 50.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Damping", &camera.damping, 1.0f, 12.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Max speed", &camera.maxSpeed, 1.0f, 12.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Field of view", &settings.fieldOfView, 30.0f, 90.0f);
        if (ImGui::Button("Reset camera"))
        {
            camera.Reset();
        }
        ImGui::TextUnformatted("WASD / Q,E: move; Shift: boost; RMB: look.");
        ImGui::End();
    }

    inline void DrawSkeletalLighting(int lightMode, bool showNormals, bool animateLights)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 145.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev: Skeletal Lighting");
        const char* modes[] = {"All lights", "Directional", "Point", "Spot"};
        ImGui::Text("5: light mode: %s", modes[lightMode]);
        ImGui::Text("6: world normals: %s", showNormals ? "on" : "off");
        ImGui::Text("7: focus model | 8: light motion: %s", animateLights ? "on" : "paused");
        ImGui::TextUnformatted("WASD / Q,E: move; mouse: look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
