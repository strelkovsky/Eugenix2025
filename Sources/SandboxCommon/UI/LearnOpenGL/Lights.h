#pragma once

#include "SandboxCommon/Lighting/Light.h"
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <algorithm>
#include <span>

namespace Eugenix::Sandbox::UI
{
    inline void DrawLightControls(std::span<Light> lights, int& selected)
    {
        if (lights.empty())
        {
            ImGui::TextUnformatted("No lights");
            return;
        }

        const int last = static_cast<int>(lights.size()) - 1;
        selected = std::clamp(selected, 0, last);
        ImGui::SliderInt("Select Light", &selected, 0, last);

        static const char* light_types[] = {"Directional", "Point", "Spot"};

        auto& selectedLight = lights[selected];

        int type = static_cast<int>(selectedLight.type);
        if (ImGui::Combo("Light Type", &type, light_types, IM_ARRAYSIZE(light_types)))
            selectedLight.type = static_cast<LightType>(type);

        if (selectedLight.type == LightType::Directional || selectedLight.type == LightType::Spot)
        {
            ImGui::SliderFloat3("Direction", &selectedLight.direction.x, -1.0f, 1.0f);
            if (glm::length(selectedLight.direction) > .0001f)
                selectedLight.direction = glm::normalize(selectedLight.direction);
        }

        if (selectedLight.type == LightType::Point || selectedLight.type == LightType::Spot)
        {
            ImGui::SliderFloat3("Position", &selectedLight.position.x, -10.0f, 10.0f);
        }

        ImGui::ColorEdit3("Ambient", &selectedLight.ambient.x);
        ImGui::ColorEdit3("Diffuse", &selectedLight.diffuse.x);
        ImGui::ColorEdit3("Specular", &selectedLight.specular.x);

        if (selectedLight.type == LightType::Point)
        {
            ImGui::SliderFloat("Constant", &selectedLight.constant, 0.5f, 2.0f);
            ImGui::SliderFloat("Linear", &selectedLight.linear, 0.001f, 0.2f);
            ImGui::SliderFloat("Quadratic", &selectedLight.quadratic, 0.0001f, 0.1f);
        }

        if (selectedLight.type == LightType::Spot)
        {
            ImGui::SliderFloat("CutOff", &selectedLight.cutOff, 0.0f, glm::pi<float>());
        }
    }
} // namespace Eugenix::Sandbox::UI
