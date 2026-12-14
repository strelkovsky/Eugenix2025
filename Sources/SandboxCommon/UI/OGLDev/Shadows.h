#pragma once

#include <glm/glm.hpp>
#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct ShadowPCFSettings
    {
        float bias{0.0040f};
        float radius{1.0f};
        int mode{};
        bool animate{true};
    };

    inline void DrawShadowPCF(ShadowPCFSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(360, 190), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 42: shadow PCF");
        const char* modes[] = {"Split: hard | PCF", "Hard shadow", "PCF 3x3"};
        ImGui::Combo("View", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("PCF radius (texels)", &settings.radius, 0.0f, 4.0f);
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.01f, "%.4f");
        ImGui::Checkbox("Animate object", &settings.animate);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct PointShadowSettings
    {
        glm::vec3 lightPosition{1.8f, 2.4f, 0};
        float bias{0.045f};
        int viewMode{};
        bool animateLight{true};
        bool shadows{true};
    };

    inline void DrawPointShadow(PointShadowSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(395, 220), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 43: point light shadows");
        const char* views[] = {"Scene",      "Cubemap +X", "Cubemap -X", "Cubemap +Y",
                               "Cubemap -Y", "Cubemap +Z", "Cubemap -Z"};
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        ImGui::Checkbox("Shadows", &settings.shadows);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        if (ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -4.0f, 4.0f))
            settings.animateLight = false;
        ImGui::SliderFloat("Distance bias", &settings.bias, 0.0f, 0.15f, "%.3f");
        ImGui::TextUnformatted("Cubemap: dark = near; white = far / empty.");
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct DirectionalShadowSettings
    {
        float extent{7.0f};
        float azimuth{130.0f};
        float elevation{55.0f};
        float bias{0.003f};
        int viewMode{};
        bool pcf{false};
        bool coverage{false};
        bool animate{true};
    };

    inline void DrawDirectionalShadow(DirectionalShadowSettings& settings, int shadowSize)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(415, 250), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 47: directional shadows");
        const char* views[] = {"Scene", "Shadow map depth"};
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        ImGui::SliderFloat("Ortho half-size", &settings.extent, 2.0f, 15.0f, "%.1f");
        ImGui::SliderFloat("Light azimuth", &settings.azimuth, -180.0f, 180.0f, "%.0f deg");
        ImGui::SliderFloat("Light elevation", &settings.elevation, 10.0f, 85.0f, "%.0f deg");
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.01f, "%.4f");
        ImGui::Checkbox("PCF 3x3", &settings.pcf);
        ImGui::SameLine();
        ImGui::Checkbox("Show uncovered", &settings.coverage);
        ImGui::Checkbox("Animate object", &settings.animate);
        ImGui::Text("Shadow map: %d x %d", shadowSize, shadowSize);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct CascadedShadowSettings
    {
        float splitNear{10.0f};
        float splitMiddle{24.0f};
        float bias{0.0015f};
        int viewMode{};
        bool pcf{false};
        bool animate{true};
    };

    inline void DrawCascadedShadow(CascadedShadowSettings& settings, float farPlane)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(415, 240), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 49: cascaded shadows");
        const char* modes[] = {"Cascades",     "Single map", "Cascade colors", "Near depth",
                               "Middle depth", "Far depth",  "Single depth"};
        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Near split", &settings.splitNear, 5.0f, 15.0f, "%.1f");
        ImGui::SliderFloat("Middle split", &settings.splitMiddle, 16.0f, 35.0f, "%.1f");
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.01f, "%.4f");
        ImGui::Checkbox("PCF 3x3", &settings.pcf);
        ImGui::SameLine();
        ImGui::Checkbox("Animate object", &settings.animate);
        ImGui::Text("Ranges: %.1f / %.1f / %.1f", settings.splitNear, settings.splitMiddle, farPlane);
        ImGui::TextUnformatted("Cascade colors: near red, middle green, far blue.");
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct ProjectedTextureSettings
    {
        glm::vec3 projectorPosition{2.5f, 4.0f, 5.0f};
        float fov{48.0f};
        float intensity{1.5f};
        float bias{0.0015f};
        int displayMode{};
        bool enabled{true};
        bool occlusion{true};
        bool splitView{};
        bool animate{};
    };

    inline void DrawProjectedTexture(ProjectedTextureSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 330.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 67: Projected textures");
        const char* modes[] = {"Projection", "Projected UV", "Projector frustum", "Depth visibility"};
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::Checkbox("Enable projector", &settings.enabled);
        ImGui::Checkbox("Depth occlusion", &settings.occlusion);
        ImGui::Checkbox("Split: no projection | projection", &settings.splitView);
        ImGui::Checkbox("Animate projector", &settings.animate);
        ImGui::SliderFloat("Projector X", &settings.projectorPosition.x, -5.0f, 5.0f);
        ImGui::SliderFloat("Projector height", &settings.projectorPosition.y, 1.0f, 8.0f);
        ImGui::SliderFloat("Projector distance", &settings.projectorPosition.z, 1.0f, 9.0f);
        ImGui::SliderFloat("Field of view", &settings.fov, 20.0f, 90.0f, "%.0f deg");
        ImGui::SliderFloat("Intensity", &settings.intensity, 0.0f, 3.0f);
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.01f, "%.4f");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
