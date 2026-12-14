#pragma once

#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct MotionBlurSettings
    {
        float strength{2.0f};
        int mode{};
        bool animate{true};
    };

    inline void DrawMotionBlur(MotionBlurSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(400, 190), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 41: object motion blur");
        const char* modes[] = {"Motion blur", "Original color", "Motion vectors"};
        ImGui::Combo("View", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Blur strength", &settings.strength, 0.0f, 4.0f);
        ImGui::Checkbox("Animate object and bones", &settings.animate);
        ImGui::TextUnformatted("Velocity: red = X, green = Y, gray = zero.");
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
        ImGui::End();
    }

    struct HDRToneMappingSettings
    {
        float exposure{1.0f};
        float lightIntensity{18.0f};
        int method{1};
        bool splitView{true};
        bool encodeSRGB{true};
    };

    inline void DrawHDRToneMapping(HDRToneMappingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430.0f, 205.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 63: HDR and tone mapping");
        const char* methods[] = {"Clamp", "Reinhard", "Exposure", "Auto exposure"};
        ImGui::SetNextItemWidth(160.0f);
        ImGui::Combo("Method", &settings.method, methods, IM_ARRAYSIZE(methods));
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.05f, 4.0f, "%.2f");
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 60.0f, "%.1f");
        ImGui::Checkbox("Split: clamp | selected", &settings.splitView);
        ImGui::Checkbox("Encode sRGB output", &settings.encodeSRGB);
        ImGui::TextUnformatted("Auto exposure uses GPU log-average luminance.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct BloomSettings
    {
        float exposure{0.65f};
        float lightIntensity{18.0f};
        float threshold{2.0f};
        float strength{1.0f};
        int iterations{4};
        int displayMode{};
        bool enabled{true};
        bool splitView{};
    };

    inline void DrawBloom(BloomSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 265.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 66: Bloom");
        const char* modes[] = {"Composite", "HDR scene", "Bright pass", "Blurred bloom"};
        ImGui::Combo("Display", &settings.displayMode, modes, IM_ARRAYSIZE(modes));
        ImGui::Checkbox("Enable bloom", &settings.enabled);
        ImGui::Checkbox("Split: no bloom | bloom", &settings.splitView);
        ImGui::SliderFloat("Threshold", &settings.threshold, 0.0f, 20.0f, "%.2f");
        ImGui::SliderFloat("Bloom strength", &settings.strength, 0.0f, 3.0f, "%.2f");
        ImGui::SliderInt("Blur pairs", &settings.iterations, 0, 8);
        ImGui::SliderFloat("Exposure", &settings.exposure, 0.05f, 3.0f, "%.2f");
        ImGui::SliderFloat("Light intensity", &settings.lightIntensity, 0.0f, 60.0f, "%.1f");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
