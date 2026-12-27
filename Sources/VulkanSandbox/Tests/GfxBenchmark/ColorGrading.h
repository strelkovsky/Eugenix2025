#pragma once

#include <iterator>
#include <string_view>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct ColorGrading
    {
        struct Look
        {
            float temperature, tint, contrast, saturation, split, lift;
        };

        static constexpr const char* names[] = {"neutral", "cinema", "golden", "noir"};
        static constexpr Look presets[] = {
            {0.f, 0.f, 1.f, 1.f, 0.f, 0.f},
            {.045f, .025f, 1.12f, 1.06f, .23f, .012f},
            {.24f, .03f, 1.07f, 1.07f, .13f, .025f},
            {0.f, 0.f, 1.28f, 0.f, 0.f, .015f}};
        static_assert(std::size(names) == std::size(presets));
        static constexpr uint32_t size = 32;

        bool enabled = true, dirty = true, custom{};
        int preset = 1;
        Look look = presets[1];
        float strength = 1.f;
        uint32_t builds{};

        void select(int index)
        {
            preset = index;
            look = presets[index];
            dirty = true;
            custom = false;
        }

        bool configure(std::string_view name)
        {
            if (name.empty())
                return true;
            if (name == "off")
            {
                enabled = false;
                return true;
            }
            for (int i = 0; i < IM_ARRAYSIZE(names); ++i)
            {
                if (name == names[i])
                {
                    enabled = true;
                    select(i);
                    return true;
                }
            }
            return false;
        }

        const char* name() const
        {
            return custom ? "custom" : names[preset];
        }

        // Intensity is applied during presentation. It does not change the LUT.
        bool controls(const char* label = "Color grading (Tab)")
        {
            const bool toggled = ImGui::Checkbox(label, &enabled);
            if (!enabled || !ImGui::TreeNode("3D LUT"))
                return toggled;

            int selected = preset;
            if (ImGui::Combo("Preset", &selected, names, IM_ARRAYSIZE(names)))
                select(selected);
            constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
            ImGui::SliderFloat("Intensity", &strength, 0.f, 1.f, "%.2f", clamp);
            bool changed = ImGui::SliderFloat("Temperature", &look.temperature, -.5f, .5f, "%+.2f", clamp);
            changed |= ImGui::SliderFloat("Tint", &look.tint, -.5f, .5f, "%+.2f", clamp);
            changed |= ImGui::SliderFloat("Contrast", &look.contrast, .5f, 1.5f, "%.2f", clamp);
            changed |= ImGui::SliderFloat("Saturation", &look.saturation, 0.f, 1.6f, "%.2f", clamp);
            changed |= ImGui::SliderFloat("Split tone", &look.split, -.5f, .5f, "%+.2f", clamp);
            changed |= ImGui::SliderFloat("Black lift", &look.lift, 0.f, .12f, "%.3f", clamp);
            if (changed)
                custom = dirty = true;
            if (ImGui::Button("Reset preset"))
            {
                select(preset);
                strength = 1.f;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s  |  %u^3  |  %u builds", name(), size, builds);
            ImGui::TreePop();
            return toggled;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
