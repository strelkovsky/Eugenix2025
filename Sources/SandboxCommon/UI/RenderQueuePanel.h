#pragma once

#include "Engine/Render/RenderQueueStats.h"
#include "Engine/Render/QueueDebug.h"
#include "Engine/Render/BindingCache.h"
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

    inline void DrawBindingStats(const Render::BindingStats& stats, const char* pipeline, const char* vertex,
                                 const char* index = nullptr)
    {
        ImGui::Text("State cache   %3s   [F7]", stats.enabled ? "ON" : "OFF");
        ImGui::TextDisabled("Binds       sent / skip");
        auto row = [](const char* label, const Render::BindCount& count)
        { ImGui::Text("%-10s %5u / %4u", label, count.issued, count.skipped); };
        row(pipeline, stats.pipeline);
        row(vertex, stats.vertex);
        if (index)
            row(index, stats.index);
    }

    inline void DrawQueueInspector(Render::QueueDebug& debug, bool allowShortcuts = true)
    {
        if (allowShortcuts && ImGui::IsKeyPressed(ImGuiKey_F4, false))
        {
            if (debug.enabled)
                debug.Close();
            else
                debug.enabled = true;
        }
        if (allowShortcuts && ImGui::IsKeyPressed(ImGuiKey_F5, false))
        {
            debug.enabled = true;
            debug.freeze = !debug.freeze;
        }
        if (!debug.enabled)
            return;

        const auto& viewport = *ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({viewport.WorkPos.x + 12, viewport.WorkPos.y + viewport.WorkSize.y - 12},
                                ImGuiCond_Appearing, {0, 1});
        ImGui::SetNextWindowBgAlpha(.9f);
        const auto flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("Visibility [F4]", &debug.enabled, flags))
        {
            ImGui::Checkbox("Boxes", &debug.boxes);
            ImGui::SameLine();
            ImGui::Checkbox("Spheres", &debug.spheres);
            ImGui::SameLine();
            ImGui::Checkbox("Frustum", &debug.frustum);
            ImGui::Checkbox("Freeze frustum [F5]", &debug.freeze);
            ImGui::TextDisabled(debug.freeze ? "Move the camera to inspect the volume."
                                             : "Freeze to inspect from another angle.");
            ImGui::Separator();
            ImGui::TextColored({.24f, .94f, .57f, 1}, "Inside");
            ImGui::SameLine();
            ImGui::TextColored({1, .26f, .25f, 1}, "Outside");
            ImGui::SameLine();
            ImGui::TextColored({1, .82f, .24f, 1}, "Frustum");
        }
        ImGui::End();
        if (!debug.enabled)
            debug.Close();
    }

    inline void DrawQueueStats(const Render::RenderQueueStats& stats, double sortUs)
    {
        ImGui::TextColored({0.52f, 0.85f, 1, 1}, "RENDER QUEUE x%zu   [F4]", stats.queues);
        ImGui::Text("Frustum cull  %3s  [F10]", stats.frustumCulling ? "ON" : "OFF");
        ImGui::Text("Culled / tested %3zu/%4zu", stats.culled, stats.tested);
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
        ImGui::Text("Batches     %4zu -> %4zu", a.batches, b.batches);
        ImGui::Text("Largest batch  %9zu", stats.largestBatch);
        if (stats.supportsInstancing)
        {
            ImGui::Text("Instancing    %3s   [F9]", stats.autoInstance ? "ON" : "OFF");
            ImGui::Text("Groups / items %4zu/%4zu", stats.instancedDraws, stats.instancedItems);
            ImGui::Text("Saved / possible %3zu/%3zu", stats.savedDraws(), stats.potentialDrawSavings);
        }
        else
            ImGui::Text("Est. fewer calls %7zu", stats.potentialDrawSavings);
    }

    // Standalone overlay for samples without the Vulkan command counters.
    class RenderQueuePanel
    {
      public:
        void draw(Render::RenderQueueStats& stats, Render::BindingStats& bindings, Render::QueueDebug& debug)
        {
            if (!stats.queues && !bindings.pipeline.issued && !bindings.vertex.issued)
                return;
            if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
                _visible = !_visible;
            if (stats.queues)
                DrawQueueInspector(debug);
            if (_visible)
            {
                if (BeginStatsOverlay("##QueueStats"))
                {
                    if (stats.queues)
                    {
                        DrawQueueStats(stats, stats.sortUs);
                        ImGui::Separator();
                    }
                    DrawBindingStats(bindings, "Program", "VAO");
                    ImGui::TextDisabled("[F3] Hide");
                }
                ImGui::End();
            }
            if (stats.queues && ImGui::IsKeyPressed(ImGuiKey_F6, false))
                stats.sortOpaque = !stats.sortOpaque;
            if (stats.supportsInstancing && ImGui::IsKeyPressed(ImGuiKey_F9, false))
                stats.autoInstance = !stats.autoInstance;
            if (stats.queues && ImGui::IsKeyPressed(ImGuiKey_F10, false))
                stats.frustumCulling = !stats.frustumCulling;
            if (ImGui::IsKeyPressed(ImGuiKey_F7, false))
                bindings.enabled = !bindings.enabled;
        }

      private:
        bool _visible = true;
    };
} // namespace Eugenix::Sandbox::UI
