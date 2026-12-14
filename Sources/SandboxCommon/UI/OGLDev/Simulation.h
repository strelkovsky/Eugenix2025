#pragma once

#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    struct ComputeParticlesSettings
    {
        int particleCount{32768};
        float strength{24.0f};
        float pointSize{2.5f};
        bool paused{};
    };

    [[nodiscard]] inline bool DrawComputeParticles(ComputeParticlesSettings& settings, int maxParticles,
                                                   float& accumulator)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390.0f, 200.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 57: Compute particles");
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderInt("Particles", &settings.particleCount, 1024, maxParticles);
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("Attraction", &settings.strength, 1.0f, 60.0f);
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("Point size", &settings.pointSize, 1.0f, 6.0f);
        if (ImGui::Checkbox("Pause", &settings.paused))
        {
            accumulator = 0.0f;
        }
        ImGui::SameLine();
        const bool reset = ImGui::Button("Reset");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::TextUnformatted("Particles are simulated on the GPU.");
        ImGui::End();
        return reset;
    }

    struct ComputeClothSettings
    {
        float stiffness{1000.0f};
        float damping{0.6f};
        float wind{0.35f};
        bool paused{};
        bool wireframe{};
    };

    [[nodiscard]] inline bool DrawComputeCloth(ComputeClothSettings& settings, float& accumulator)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(400.0f, 220.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 61: Compute cloth");
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("Spring stiffness", &settings.stiffness, 500.0f, 2000.0f, "%.0f");
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("Damping", &settings.damping, 0.2f, 1.5f, "%.2f");
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("Wind force", &settings.wind, 0.0f, 1.0f, "%.2f");
        if (ImGui::Checkbox("Pause", &settings.paused))
        {
            accumulator = 0.0f;
        }
        ImGui::SameLine();
        const bool reset = ImGui::Button("Reset");
        ImGui::Checkbox("Show triangles", &settings.wireframe);
        ImGui::TextUnformatted("Five points on the top edge are pinned.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
        return reset;
    }
} // namespace Eugenix::Sandbox::UI
