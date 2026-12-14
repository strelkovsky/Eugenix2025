#pragma once

#include <glm/glm.hpp>
#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct PBRIBLSettings
    {
        glm::vec3 albedo{0.5f, 0.035f, 0.02f};
        glm::vec3 lightPosition{-5.0f, 6.0f, 10.0f};
        float lightIntensity{100.0f};
        float environmentIntensity{1.0f};
        int iblMode{2};
        float exposure{1.0f};
        int displayMode{};
        bool animateLight{};
    };

    inline void DrawPBRIBL(PBRIBLSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 270.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: PBR IBL");
        const char* modes[] = {"Final",       "Direct diffuse", "Direct specular",
                               "IBL diffuse", "IBL specular",   "Metallic / roughness"};
        ImGui::Combo("View", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        const char* iblModes[] = {"Off", "Diffuse", "Diffuse + specular"};
        ImGui::Combo("Environment", &settings.iblMode, iblModes, IM_ARRAYSIZE(iblModes));
        ImGui::SliderFloat("IBL intensity", &settings.environmentIntensity, 0.0f, 3.0f);
        ImGui::ColorEdit3("Albedo (linear)", &settings.albedo.x);
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 1000.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.05f, 3.0f);
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -15.0f, 15.0f);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::TextUnformatted("Rows: metallic; columns: roughness.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct PBRLightingSettings
    {
        glm::vec3 albedo{0.5f, 0.035f, 0.02f};
        glm::vec3 lightPosition{-5.0f, 6.0f, 10.0f};
        float lightIntensity{350.0f};
        float exposure{1.0f};
        int displayMode{};
        bool animateLight{};
    };

    inline void DrawPBRLighting(PBRLightingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 220.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: PBR Lighting");
        const char* modes[] = {"Final", "Diffuse", "Specular", "Metallic / roughness"};
        ImGui::Combo("View", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::ColorEdit3("Albedo (linear)", &settings.albedo.x);
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 1000.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.05f, 3.0f);
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -15.0f, 15.0f);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::TextUnformatted("Rows: metallic; columns: roughness.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct PhysBloomSettings
    {
        float exposure{0.65f};
        float lightIntensity{18.0f};
        float filterRadius{1.0f};
        float strength{0.18f};
        int displayMode{};
        bool enabled{true};
        bool splitView{};
    };

    inline void DrawPhysBloom(PhysBloomSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 265.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Physically Based Bloom");
        const char* modes[] = {"Composite", "HDR scene", "Bloom pyramid"};
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::Checkbox("Enable bloom", &settings.enabled);
        ImGui::Checkbox("Split: no bloom | bloom", &settings.splitView);
        ImGui::SliderFloat("Bloom strength", &settings.strength, 0.0f, 1.0f, "%.2f");
        ImGui::SliderFloat("Filter radius", &settings.filterRadius, 0.25f, 3.0f, "%.2f");
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.05f, 3.0f, "%.2f");
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 60.0f, "%.1f");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
