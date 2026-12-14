#pragma once

#include "SandboxCommon/Camera/LessonCamera.h"
#include <glm/glm.hpp>
#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct DeferredShadingSettings
    {
        int viewMode{};
        bool rotate{true};
    };

    inline void DrawDeferredShading(DeferredShadingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390, 180), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 35: G-buffer");
        const char* views[] = {"All four", "World position", "Albedo", "World normal", "UV"};
        ImGui::SetNextItemWidth(160);
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        ImGui::Checkbox("Rotate cubes", &settings.rotate);
        ImGui::TextUnformatted("Top: position | albedo");
        ImGui::TextUnformatted("Bottom: normal | UV");
        ImGui::TextUnformatted("1-5: select view; WASD/Q,E: move; RMB: look.");
        ImGui::End();
    }

    struct DeferredLightingSettings
    {
        bool animate{true};
        bool directional{true};
        bool points{true};
    };

    inline void DrawDeferredLightControls(DeferredLightingSettings& settings)
    {
        ImGui::Checkbox("Directional light", &settings.directional);
        ImGui::Checkbox("Point lights", &settings.points);
        ImGui::Checkbox("Animate", &settings.animate);
    }

    inline void DrawDeferredLighting(DeferredLightingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 36: deferred lighting");
        DrawDeferredLightControls(settings);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::TextUnformatted("Light volumes demonstrate tutorial 36 limitations.");
        ImGui::End();
    }

    inline void DrawDeferredStencil(DeferredLightingSettings& settings, LessonCamera& camera)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 37: stencil light volumes");
        DrawDeferredLightControls(settings);
        if (ImGui::Button("Camera inside red light"))
            camera =
                LessonCamera(glm::vec3(-2.0f, 1.1f, 1.0f), glm::vec3(0, 1, 0), -90.0f, -10.0f, 4.0f, 0.12f);
        ImGui::SameLine();
        if (ImGui::Button("Reset camera"))
            camera = LessonCamera(glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::TextUnformatted("Stencil restricts each point light to its volume.");
        ImGui::End();
    }

    struct SSAOSettings
    {
        float radius{0.8f};
        float bias{0.025f};
        float intensity{1.0f};
        int mode{4};
        bool animate{true};
    };

    inline void DrawSSAOControls(SSAOSettings& settings, const char* title, const char* const* views,
                                 int viewCount)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390, 210), ImGuiCond_Appearing);
        ImGui::Begin(title);

        ImGui::Combo("View", &settings.mode, views, viewCount);
        ImGui::SliderFloat("Radius", &settings.radius, 0.1f, 2.0f);
        ImGui::SliderFloat("Bias", &settings.bias, 0.0f, 0.15f);
        ImGui::SliderFloat("Intensity", &settings.intensity, 0.0f, 1.0f);
        ImGui::Checkbox("Animate object", &settings.animate);
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    inline void DrawSSAO(SSAOSettings& settings)
    {
        const char* views[] = {"SSAO on", "SSAO off", "Raw AO", "Blurred AO", "Split: off | on"};
        DrawSSAOControls(settings, "OGLDev 45: SSAO", views, IM_ARRAYSIZE(views));
    }

    inline void DrawSSAODepth(SSAOSettings& settings)
    {
        const char* views[] = {"SSAO on",          "SSAO off",        "Raw AO",
                               "Blurred AO",       "Split: off | on", "Reconstructed position",
                               "Linear view depth"};
        DrawSSAOControls(settings, "OGLDev 46: SSAO depth reconstruction", views, IM_ARRAYSIZE(views));
    }

    struct SSAOVideoSettings
    {
        float radius{1.5f};
        float bias{0.025f};
        float distanceScale{0.8f};
        float occlusionScale{4.0f};
        float intensity{1.0f};
        int displayMode{4};
        bool animate{true};
    };

    inline void DrawSSAOVideo(SSAOVideoSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(410.0f, 245.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 62: SSAO");
        const char* modes[] = {"SSAO on", "SSAO off", "Raw AO", "Filtered AO", "Split: off | on"};
        ImGui::SetNextItemWidth(160.0f);
        ImGui::Combo("View", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Radius", &settings.radius, 0.1f, 3.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.25f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Distance scale", &settings.distanceScale, 0.1f, 3.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Occlusion scale", &settings.occlusionScale, 0.1f, 8.0f);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Intensity", &settings.intensity, 0.0f, 1.0f);
        ImGui::Checkbox("Animate object", &settings.animate);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
