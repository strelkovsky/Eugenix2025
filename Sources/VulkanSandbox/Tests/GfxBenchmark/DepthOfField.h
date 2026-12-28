#pragma once

#include <iterator>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct DepthOfField
    {
        static constexpr const char* names[] = {"tour", "close", "bokeh"};

        bool enabled = true, follow = true, visualize{}, hexagonal{};
        int preset{};
        float distance = 15.f, pupil = 32.f, radius = 8.f, highlights = 0.3f;

        void select(int index)
        {
            enabled = true;
            visualize = false;
            preset = index;
            follow = index == 0;
            distance = index == 0 ? 15.f : index == 1 ? 5.f : 2.8f;
            pupil = index == 0 ? 32.f : index == 1 ? 60.f : 84.f;
            radius = index == 0 ? 8.f : index == 1 ? 12.f : 16.f;
            highlights = index == 0 ? .3f : index == 1 ? .7f : 1.2f;
            hexagonal = index == 2;
        }

        bool configure(std::string_view mode)
        {
            if (mode.empty())
                return true;
            if (mode == "off")
                enabled = false;
            else if (mode == "coc")
                visualize = true;
            else
            {
                for (int i = 0; i < IM_ARRAYSIZE(names); ++i)
                    if (mode == names[i])
                    {
                        select(i);
                        return true;
                    }
                return false;
            }
            return true;
        }

        void lensControls()
        {
            constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
            ImGui::SliderFloat("Entrance pupil (mm)", &pupil, 0.f, 100.f, "%.1f", clamp);
            ImGui::SliderFloat("Max radius at 1080p", &radius, 1.f, 20.f, "%.1f px", clamp);
            ImGui::SliderFloat("Highlight boost", &highlights, 0.f, 2.f, "%.2f", clamp);
            ImGui::Checkbox("Hexagonal aperture", &hexagonal);
            ImGui::Checkbox("Show CoC (near orange, far blue)", &visualize);
        }

        bool controls(float focus)
        {
            const bool toggled = ImGui::Checkbox("Depth of field (.)", &enabled);
            if (!enabled || !ImGui::TreeNode("Focus and bokeh"))
                return toggled;

            const bool oldView = visualize;
            int index = preset;
            if (ImGui::Combo("Preset", &index, names, IM_ARRAYSIZE(names)))
                select(index);
            if (ImGui::Checkbox("Follow tour target", &follow) && !follow)
                distance = focus;
            constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
            if (follow)
                ImGui::TextDisabled("Focus %.2f m (held in free camera)", focus);
            else
                ImGui::SliderFloat("Focus (m)", &distance, .5f, 100.f, "%.2f",
                                   clamp | ImGuiSliderFlags_Logarithmic);
            lensControls();
            if (ImGui::Button("Reset focus preset"))
                select(preset);
            ImGui::TreePop();
            return toggled || oldView != visualize;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
