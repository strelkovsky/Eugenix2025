#pragma once

#include <glm/glm.hpp>
#include <imgui.h>
#include <algorithm>

namespace Eugenix::Sandbox::UI
{
    struct AdvancedLightingSettings
    {
        glm::vec3 lightPosition{0.0f, 1.5f, 0.0f};
        float phongExponent{4.0f};
        float blinnMultiplier{4.0f};
        float specularStrength{0.6f};
        int viewMode{};
        bool specularOnly{};
        bool showPattern{true};
        bool animateLight{};
    };

    inline void DrawAdvancedLighting(AdvancedLightingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(455.0f, 285.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Advanced Lighting");
        ImGui::PushItemWidth(200.0f);
        const char* modes[] = {"Split: Phong | Blinn-Phong", "Phong", "Blinn-Phong", "Specular difference",
                               "Phong cutoff"};
        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Phong exponent", &settings.phongExponent, 1.0f, 64.0f, "%.1f");
        ImGui::SliderFloat("Blinn exponent multiplier", &settings.blinnMultiplier, 1.0f, 8.0f, "%.1f");
        ImGui::SliderFloat("Specular strength", &settings.specularStrength, 0.0f, 3.0f, "%.2f");
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -5.0f, 5.0f);
        settings.lightPosition.y = std::max(settings.lightPosition.y, 0.1f);
        ImGui::Checkbox("Specular only", &settings.specularOnly);
        ImGui::Checkbox("Floor pattern", &settings.showPattern);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::Text("Blinn exponent: %.1f", settings.phongExponent * settings.blinnMultiplier);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }

    struct AreaLightsSettings
    {
        glm::vec3 lightCenter{0.0f, 3.0f, 0.0f};
        glm::vec2 lightSize{3.5f, 2.0f};
        float roughness{0.4f};
        float intensity{6.0f};
        float exposure{1.0f};
        int mode{};
    };

    inline void DrawAreaLights(AreaLightsSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430, 250), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Area Lights (LTC)");
        const char* modes[] = {"Diffuse + specular", "Diffuse", "Specular"};
        ImGui::Combo("View", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Roughness", &settings.roughness, 0.05f, 1.0f);
        ImGui::SliderFloat2("Light size", &settings.lightSize.x, 0.2f, 6.0f);
        ImGui::SliderFloat3("Light position", &settings.lightCenter.x, -5.0f, 5.0f);
        ImGui::SliderFloat("Intensity", &settings.intensity, 0.0f, 20.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.1f, 3.0f);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct GammaCorrectionSettings
    {
        float lightIntensity{1.0f};
        int attenuationMode{};
        int viewMode{};
        int errorMode{};
    };

    inline void DrawGammaCorrection(GammaCorrectionSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(485.0f, 285.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Gamma Correction");
        ImGui::PushItemWidth(220.0f);
        const char* views[] = {"Split: incorrect | correct", "Correct", "Incorrect", "Difference x3"};
        const char* errors[] = {"No decode or output encode", "No texture decode", "No output encoding",
                                "Double output encoding"};
        const char* attenuation[] = {"1 / (1 + distance^2)", "1 / (1 + distance)"};
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        ImGui::Combo("Incorrect pipeline", &settings.errorMode, errors, IM_ARRAYSIZE(errors));
        ImGui::Combo("Attenuation", &settings.attenuationMode, attenuation, IM_ARRAYSIZE(attenuation));
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 3.0f, "%.2f");
        ImGui::TextUnformatted("Correct: sRGB decode -> linear light -> sRGB output.");
        ImGui::TextUnformatted("Linear 0.5 encodes to about 0.735 sRGB.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }

    struct NormalMappingSettings
    {
        glm::vec3 lightPosition{-1.5f, 1.5f, 3.0f};
        float normalStrength{1.0f};
        float rotation{15.0f};
        int viewMode{};
        bool showPattern{true};
        bool animateLight{true};
    };

    inline void DrawNormalMapping(NormalMappingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 230.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Normal Mapping");
        ImGui::PushItemWidth(200.0f);
        const char* modes[] = {"Split: flat | normal map", "Flat normal", "Normal map",
                               "Tangent-space normal", "World-space normal"};
        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Normal strength", &settings.normalStrength, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Surface rotation", &settings.rotation, -60.0f, 60.0f, "%.1f deg");
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -4.0f, 4.0f);
        ImGui::Checkbox("Show color pattern", &settings.showPattern);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }

    struct ParallaxMappingSettings
    {
        glm::vec3 lightPosition{-1.5f, 1.5f, 3.0f};
        float normalStrength{1.0f};
        float heightScale{0.06f};
        int parallaxMode{3};
        int layerCount{32};
        float rotation{15.0f};
        int viewMode{};
        bool showPattern{true};
        bool animateLight{true};
    };

    inline void DrawParallaxMapping(ParallaxMappingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 300.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Parallax Mapping");
        ImGui::PushItemWidth(200.0f);
        const char* modes[] = {"Split: no parallax | parallax", "Flat normal", "Normal map",
                               "Tangent-space normal", "World-space normal"};
        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        const char* parallaxModes[] = {"Off", "Basic", "Steep", "Occlusion"};
        ImGui::Combo("Parallax", &settings.parallaxMode, parallaxModes, IM_ARRAYSIZE(parallaxModes));
        ImGui::SliderFloat("Height scale", &settings.heightScale, 0.0f, 0.15f, "%.3f");
        ImGui::SliderInt("Layers", &settings.layerCount, 8, 64);
        ImGui::SliderFloat("Normal strength", &settings.normalStrength, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Surface rotation", &settings.rotation, -60.0f, 60.0f, "%.1f deg");
        ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -4.0f, 4.0f);
        ImGui::Checkbox("Show color pattern", &settings.showPattern);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }

    struct PointShadowsSettings
    {
        glm::vec3 lightPosition{1.8f, 2.4f, 0.0f};
        float bias{0.045f};
        float pcfRadius{0.12f};
        int viewMode{};
        bool shadows{true};
        bool pcf{true};
        bool animateLight{};
    };

    inline void DrawPointShadows(PointShadowsSettings& settings, int shadowSize)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 265.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Point Shadows");
        ImGui::PushItemWidth(200.0f);
        const char* views[] = {"Scene",    "Shadow visibility", "Split: hard | PCF", "Depth +X", "Depth -X",
                               "Depth +Y", "Depth -Y",          "Depth +Z",          "Depth -Z"};
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        ImGui::Checkbox("Enable shadows", &settings.shadows);
        ImGui::Checkbox("PCF 20 samples", &settings.pcf);
        ImGui::SliderFloat("PCF radius", &settings.pcfRadius, 0.0f, 0.6f, "%.3f");
        ImGui::SliderFloat("Distance bias", &settings.bias, 0.0f, 0.20f, "%.3f");
        if (ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -4.0f, 4.0f))
        {
            settings.animateLight = false;
        }
        ImGui::Checkbox("Animate light", &settings.animateLight);
        ImGui::Text("Depth cubemap: %d x %d per face", shadowSize, shadowSize);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }

    struct ShadowMappingSettings
    {
        float bias{0.0015f};
        float pcfRadius{1.0f};
        float extent{6.0f};
        float lightAzimuth{130.0f};
        float lightElevation{50.0f};
        float previewMin{0.2f};
        float previewMax{0.7f};
        int viewMode{};
        bool slopeBias{true};
        bool pcf{true};
        bool frontFaceCulling{};
        bool animate{};
    };

    inline void DrawShadowMapping(ShadowMappingSettings& settings, int shadowSize)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(460.0f, 350.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Shadow Mapping");
        ImGui::PushItemWidth(200.0f);
        const char* modes[] = {"Scene", "Shadow visibility", "Light frustum coverage", "Split: hard | PCF",
                               "Light depth map"};
        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        if (settings.viewMode == 4)
        {
            ImGui::SliderFloat("Preview min", &settings.previewMin, 0.0f, 0.99f, "%.2f");
            ImGui::SliderFloat("Preview max", &settings.previewMax, 0.01f, 1.0f, "%.2f");
            settings.previewMax = std::max(settings.previewMax, settings.previewMin + 0.01f);
        }
        ImGui::SliderFloat("Depth bias", &settings.bias, 0.0f, 0.02f, "%.4f");
        ImGui::Checkbox("Slope-scaled bias", &settings.slopeBias);
        ImGui::Checkbox("PCF 3x3", &settings.pcf);
        ImGui::SliderFloat("PCF radius (texels)", &settings.pcfRadius, 0.0f, 3.0f, "%.1f");
        ImGui::Checkbox("Front-face cull (cubes)", &settings.frontFaceCulling);
        ImGui::SliderFloat("Light frustum half-size", &settings.extent, 2.0f, 12.0f, "%.1f");
        ImGui::SliderFloat("Light azimuth", &settings.lightAzimuth, -180.0f, 180.0f, "%.0f deg");
        ImGui::SliderFloat("Light elevation", &settings.lightElevation, 10.0f, 85.0f, "%.0f deg");
        ImGui::Checkbox("Animate cube", &settings.animate);
        ImGui::Text("Shadow map: %d x %d", shadowSize, shadowSize);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::PopItemWidth();
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
