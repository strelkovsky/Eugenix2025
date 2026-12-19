#pragma once

#include <cstdint>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct ScreenSpaceGI
    {
        bool enabled = true, temporal = true, view{};
        float radius = 6.f, intensity = 1.65f, radianceLimit = 4.f;

        bool configure(std::string_view mode)
        {
            if (mode.empty())
                return true;
            if (mode != "off" && mode != "spatial" && mode != "temporal" && mode != "bounce")
                return false;
            enabled = mode != "off";
            temporal = mode != "spatial";
            view = mode == "bounce";
            return true;
        }

        const char* name() const
        {
            return view ? "bounce" : temporal ? "temporal" : "spatial";
        }

        bool controls(uint32_t& frame)
        {
            bool changed = ImGui::Checkbox("Screen-space GI (-)", &enabled);
            if (!enabled || !ImGui::TreeNode("Diffuse bounce"))
                return changed;

            changed |= ImGui::Checkbox("Bounce only (Shift+-)", &view);
            changed |= ImGui::Checkbox("Temporal SSGI", &temporal);
            constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
            ImGui::SliderFloat("Bounce strength", &intensity, 0.f, 3.f, "%.2f", clamp);
            if (ImGui::SliderFloat("Bounce radius (m)", &radius, .5f, 10.f, "%.2f", clamp))
                frame = 0;
            if (ImGui::SliderFloat("Source radiance cap", &radianceLimit, .5f, 8.f, "%.2f", clamp))
                frame = 0;
            if (ImGui::Button("Reset SSGI"))
            {
                changed |= view || !temporal;
                *this = ScreenSpaceGI{};
                frame = 0;
            }
            ImGui::TreePop();
            return changed;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
