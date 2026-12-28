#pragma once

#include <iterator>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct MotionBlur
    {
        static constexpr const char* names[] = {"short", "cinema", "long"};
        static constexpr float angles[] = {90.f, 180.f, 360.f};
        static_assert(std::size(names) == std::size(angles));

        bool enabled = true;
        int preset = 1;
        float angle = angles[1], radius = 12.f;
        int pairs = 8;

        void select(int index)
        {
            enabled = true;
            preset = index;
            angle = angles[index];
        }

        bool configure(std::string_view mode)
        {
            if (mode.empty())
                return true;
            if (mode == "off")
            {
                enabled = false;
                return true;
            }
            for (int i = 0; i < IM_ARRAYSIZE(names); ++i)
            {
                if (mode == names[i])
                {
                    select(i);
                    return true;
                }
            }
            return false;
        }

        const char* name() const
        {
            return angle == angles[preset] ? names[preset] : "custom";
        }

        bool controls(const char* label = "Motion blur (,)")
        {
            const bool toggled = ImGui::Checkbox(label, &enabled);
            if (!enabled || !ImGui::TreeNode("Shutter"))
                return toggled;

            int index = preset;
            if (ImGui::Combo("Shutter preset", &index, names, IM_ARRAYSIZE(names)))
                select(index);
            constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
            ImGui::SliderFloat("Shutter angle", &angle, 0.f, 360.f, "%.0f deg", clamp);
            ImGui::SliderFloat("Max trail radius", &radius, 1.f, 16.f, "%.1f px", clamp);
            ImGui::SliderInt("Max sample pairs", &pairs, 2, 12, "%d", clamp);
            if (ImGui::Button("Reset shutter"))
                *this = MotionBlur{};
            ImGui::TreePop();
            return toggled;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
