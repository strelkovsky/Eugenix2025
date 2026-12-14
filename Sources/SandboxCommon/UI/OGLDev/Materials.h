#pragma once

#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct CubemapConversionSettings
    {
        int displayMode{};
    };

    inline void DrawCubemapConversion(CubemapConversionSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390.0f, 130.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 56: Cubemap conversion");
        const char* modes[] = {"Split comparison", "Panorama", "Cubemap"};
        ImGui::SetNextItemWidth(160.0f);
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::TextUnformatted("Left: panorama. Right: generated cubemap.");
        ImGui::TextUnformatted("Hold RMB to look around; WASD / Q,E: move.");
        ImGui::TextUnformatted("The background responds to rotation only.");
        ImGui::End();
    }

    struct BindlessTexturesSettings
    {
        int firstTexture{};
        bool useBindless{};
        bool animate{true};
    };

    inline void DrawBindlessTextures(BindlessTexturesSettings& settings, int textureCount, bool available,
                                     const char* label, const char* reason)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430.0f, 170.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 59: Bindless textures");
        ImGui::Text("Bindless path: %s", available ? "available" : "unavailable");
        if (!available)
        {
            ImGui::TextWrapped("%s", reason);
        }
        ImGui::BeginDisabled(!available);
        ImGui::Checkbox(label, &settings.useBindless);
        ImGui::EndDisabled();
        ImGui::Checkbox("Animate texture selection", &settings.animate);
        ImGui::SliderInt("First texture", &settings.firstTexture, 0, textureCount - 1);
        ImGui::TextUnformatted("Four draws; texture index is uniform per draw.");
        ImGui::End();
    }

    struct FresnelEnvironmentSettings
    {
        float ior{1.52f};
        int displayMode{};
    };

    inline void DrawFresnelEnvironment(FresnelEnvironmentSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(405.0f, 190.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 60: Fresnel");
        const char* modes[] = {"Fresnel mix", "Reflection", "Refraction", "Fresnel factor"};
        ImGui::SetNextItemWidth(160.0f);
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Material IOR", &settings.ior, 1.0f, 2.5f, "%.2f");
        const float ratio = (1.0f - settings.ior) / (1.0f + settings.ior);
        ImGui::Text("Normal-incidence reflectance F0: %.3f", ratio * ratio);
        ImGui::TextUnformatted("White = reflection, black = refraction.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct PBRGLTFSettings
    {
        float metallicScale{1.0f};
        float roughnessScale{1.0f};
        float lightIntensity{2.0f};
        float environmentIntensity{1.0f};
        float exposure{1.0f};
        int displayMode{};
        bool useNormalMap{true};
        bool rotate{false};
    };

    inline void DrawPBRGLTF(PBRGLTFSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(410.0f, 285.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 64: PBR and glTF");
        const char* modes[] = {"PBR", "Base color", "Metallic", "Roughness", "Occlusion", "World normal"};
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Metallic scale", &settings.metallicScale, 0.0f, 2.0f);
        ImGui::SliderFloat("Roughness scale", &settings.roughnessScale, 0.0f, 2.0f);
        ImGui::SliderFloat("Direct light", &settings.lightIntensity, 0.0f, 5.0f);
        ImGui::SliderFloat("Environment", &settings.environmentIntensity, 0.0f, 5.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.1f, 4.0f);
        ImGui::Checkbox("Normal map", &settings.useNormalMap);
        ImGui::Checkbox("Rotate", &settings.rotate);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct ClearcoatSettings
    {
        float lightIntensity{2.0f};
        float environmentIntensity{1.0f};
        float exposure{1.0f};
        float coatScale{1.0f};
        int displayMode{};
        bool useNormalMap{true};
        bool useClearcoatNormal{true};
        bool coatEnabled{true};
        bool splitView{false};
        bool rotate{false};
    };

    inline void DrawClearcoat(ClearcoatSettings& settings, float& coatRoughness)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(425.0f, 340.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 65: Clearcoat");
        const char* modes[] = {"Coated material", "Base normal",  "Coat normal",
                               "Coat weight",     "Coat Fresnel", "Coat light"};
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::Checkbox("Enable clearcoat", &settings.coatEnabled);
        ImGui::Checkbox("Split: no coat | coat", &settings.splitView);
        ImGui::SliderFloat("Coat intensity", &settings.coatScale, 0.0f, 1.0f);
        ImGui::SliderFloat("Coat roughness", &coatRoughness, 0.0f, 1.0f);
        ImGui::SliderFloat("Direct light", &settings.lightIntensity, 0.0f, 5.0f);
        ImGui::SliderFloat("Environment", &settings.environmentIntensity, 0.0f, 5.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.1f, 4.0f);
        ImGui::Checkbox("Base normal map", &settings.useNormalMap);
        ImGui::Checkbox("Coat normal map", &settings.useClearcoatNormal);
        ImGui::Checkbox("Rotate", &settings.rotate);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
