#pragma once

#include "Engine/Render/RenderQueueStats.h"
#include <imgui.h>

namespace Eugenix::Sandbox::UI
{
    inline bool BeginStatsOverlay(const char* name)
    {
        const auto& viewport = *ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({viewport.WorkPos.x + viewport.WorkSize.x - 12, viewport.WorkPos.y + 12},
                                ImGuiCond_Always, {1, 0});
        ImGui::SetNextWindowBgAlpha(0.86f);
        constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoFocusOnAppearing;
        return ImGui::Begin(name, nullptr, flags);
    }

    inline void DrawQueueStats(const Render::RenderQueueStats& stats, double sortUs)
    {
        ImGui::TextColored({0.52f, 0.85f, 1, 1}, "RENDER QUEUE x%zu", stats.queues);
        ImGui::Text("Opaque sort   %3s   [F6]", stats.sortOpaque ? "ON" : "OFF");
        ImGui::Text("CPU sort      %7.2f us", sortUs);
        ImGui::Text("Opaque / alpha %4zu / %zu", stats.opaque, stats.transparent);
        ImGui::Text("Moved slots    %9zu", stats.moved);
        ImGui::TextDisabled("ID runs       in -> out");
        const auto& a = stats.submitted;
        const auto& b = stats.ordered;
        ImGui::Text("Pipeline    %4zu -> %4zu", a.pipelines, b.pipelines);
        ImGui::Text("Material    %4zu -> %4zu", a.materials, b.materials);
        ImGui::Text("Mesh        %4zu -> %4zu", a.meshes, b.meshes);
    }

    // Standalone overlay for samples without the Vulkan command counters.
    class RenderQueuePanel
    {
      public:
        void draw(Render::RenderQueueStats& stats)
        {
            if (!stats.queues)
                return;
            if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
                _visible = !_visible;
            if (_visible)
            {
                if (BeginStatsOverlay("##QueueStats"))
                {
                    DrawQueueStats(stats, stats.sortUs);
                    ImGui::TextDisabled("[F3] Hide");
                }
                ImGui::End();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_F6, false))
                stats.sortOpaque = !stats.sortOpaque;
        }

      private:
        bool _visible = true;
    };
} // namespace Eugenix::Sandbox::UI
