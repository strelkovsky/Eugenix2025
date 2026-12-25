#pragma once

#include <imgui.h>
#include "RenderStats.h"
#include "Render/Vulkan/PipelineCache.h"
#include "SandboxCommon/UI/RenderQueuePanel.h"

namespace Eugenix::Vulkan
{
    class RenderStatsPanel
    {
      public:
        bool visible = true;
        bool sortOpaque = true;
        bool autoInstance = true;
        bool frustumCulling = true;
        bool cacheEnabled = true;
        bool descriptorCacheEnabled = true;

        // Publish counts for the last completed submission. Average timings to keep them readable.
        void publish(const RenderStats& frame)
        {
            // Compare completed frames only. An older frame can still be in flight after a mode change.
            if (_latest && (_latest->queue.sortOpaque != frame.queue.sortOpaque ||
                            _latest->queue.autoInstance != frame.queue.autoInstance ||
                            _latest->queue.frustumCulling != frame.queue.frustumCulling ||
                            _latest->bindings.enabled != frame.bindings.enabled ||
                            _latest->descriptorCacheEnabled != frame.descriptorCacheEnabled))
            {
                _hasInterval = false;
                _nextRefresh = _cpuSum = _gpuSum = _sortSum = 0;
                _cpuCount = _gpuCount = 0;
            }
            _latest = frame;
            _sortSum += frame.queue.sortUs;
            _cpuSum += frame.cpuMs;
            ++_cpuCount;
            if (frame.gpuMs)
            {
                _gpuSum += *frame.gpuMs;
                ++_gpuCount;
            }
            const double now = ImGui::GetTime();
            // Show a running average during startup instead of holding the pipeline creation cost.
            if (!_nextRefresh)
                _nextRefresh = now + 0.25;
            if (!_hasInterval || now >= _nextRefresh)
            {
                _cpu = _cpuSum / _cpuCount;
                _sort = _sortSum / _cpuCount;
                if (_gpuCount)
                    _gpu = _gpuSum / _gpuCount;
                else
                    _gpu.reset();
            }
            if (now >= _nextRefresh)
            {
                _hasInterval = true;
                _cpuSum = _gpuSum = _sortSum = 0;
                _cpuCount = _gpuCount = 0;
                _nextRefresh = now + 0.25;
            }
        }

        void draw(bool timestamps, Render::QueueDebug& debug, const PipelineCache& cache, bool shaderShortcuts)
        {
            if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F3, false))
                visible = !visible;
            if (_latest && _latest->queue.queues && !ImGui::GetIO().KeyCtrl &&
                ImGui::IsKeyPressed(ImGuiKey_F6, false))
                sortOpaque = !sortOpaque;
            if (ImGui::IsKeyPressed(ImGuiKey_F7, false))
                cacheEnabled = !cacheEnabled;
            if (_latest && _latest->setAllocations && !ImGui::GetIO().KeyCtrl &&
                ImGui::IsKeyPressed(ImGuiKey_F8, false))
                descriptorCacheEnabled = !descriptorCacheEnabled;
            if (_latest && _latest->queue.supportsInstancing && !ImGui::GetIO().KeyCtrl &&
                ImGui::IsKeyPressed(ImGuiKey_F9, false))
                autoInstance = !autoInstance;
            if (_latest && _latest->queue.queues && !ImGui::GetIO().KeyCtrl &&
                ImGui::IsKeyPressed(ImGuiKey_F10, false))
                frustumCulling = !frustumCulling;
            if (_latest && _latest->queue.queues)
                Sandbox::UI::DrawQueueInspector(debug, !ImGui::GetIO().KeyCtrl);
            if (!visible)
                return;

            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12, 10});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
            // Leave room for the queue counters at the default 1024 x 768 resolution.
            const bool showQueue = _latest && _latest->queue.queues;
            if (showQueue)
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2.f});
            if (Sandbox::UI::BeginStatsOverlay("##RenderStats"))
            {
                ImGui::TextColored({0.52f, 0.85f, 1, 1}, "RENDER STATS");
                ImGui::SameLine(158);
                ImGui::TextDisabled("[F3]");
                ImGui::TextDisabled("Ctrl+F3 resources / Ctrl+F4 timeline");
                ImGui::TextDisabled("Ctrl+M memory +P pipelines");
                ImGui::TextDisabled("Ctrl+J draw +G mesh +H log");
                ImGui::TextDisabled("Ctrl+N graph +Y sync +L lifetimes");
                if (shaderShortcuts)
                    ImGui::TextDisabled("GLSL  Ctrl+F5 reload / Ctrl+F6 watch");
                ImGui::Separator();

                const auto fps = ImGui::GetIO().Framerate;
                ImGui::Text("%5.0f FPS     %7.2f ms", fps, fps > 0 ? 1000.f / fps : 0.f);
                const auto& g = cache.stats().graphics;
                const auto& c = cache.stats().compute;
                ImGui::Text("PSO %s   %u G / %u C   %.2f ms CPU",
                            cache.mode(), g.count, c.count, g.cpuMs + c.cpuMs);
                if (g.valid + c.valid)
                    ImGui::Text("Cache hits %u/%u   %.2f ms driver", g.hits + c.hits,
                                g.valid + c.valid, g.driverMs + c.driverMs);
                else
                    ImGui::TextDisabled("Pipeline feedback N/A");
                if (!_latest)
                    ImGui::TextDisabled("Waiting for frame...");
                else
                {
                    ImGui::Text("CPU record    %7.3f ms", _cpu);
                    if (timestamps && _gpu && _latest->gpuMs)
                        ImGui::TextColored({0.50f, 0.93f, 0.72f, 1}, "GPU frame     %7.3f ms", *_gpu);
                    else
                        ImGui::TextDisabled("GPU frame     %10s", timestamps ? "pending" : "N/A");
                    ImGui::Separator();
                    const auto& s = *_latest;
                    ImGui::Text("Draw calls  %12u", s.drawCalls);
                    ImGui::Text("Draws       %12u", s.draws);
                    ImGui::Text("Instances   %12llu", static_cast<unsigned long long>(s.instances));
                    ImGui::Text("Input tris  %12llu", static_cast<unsigned long long>(s.triangles));
                    ImGui::Text("Passes      %12u", s.passes);
                    ImGui::Text("Dispatches  %12u", s.dispatches);
                    ImGui::Separator();
                    Sandbox::UI::DrawBindingStats(s.bindings, "Pipeline", "Vertex", "Index");
                    ImGui::Separator();
                    if (s.setAllocations)
                    {
                        ImGui::Text("Set cache     %3s   [F8]", s.descriptorCacheEnabled ? "ON" : "OFF");
                        ImGui::Text("Alloc / update %4u/%4u", s.setAllocations, s.setUpdates);
                        ImGui::Text("Set hits       %9u", s.setHits);
                        ImGui::Text("Bind / skip    %4u/%4u", s.descriptorSets, s.skippedSetBinds);
                    }
                    else
                        ImGui::Text("Set binds      %9u", s.descriptorSets);
                    ImGui::Text("Sampled images %9u", s.sampledImages);
                    ImGui::Text("UBO binds      %9u", s.uniformBuffers);
                    const auto& ubo = s.dynamicUniforms;
                    if (ubo.capacity)
                    {
                        ImGui::Separator();
                        ImGui::TextColored({0.52f, 0.85f, 1, 1}, "DYNAMIC UBO");
                        ImGui::Text("Writes          %8u", ubo.writes);
                        ImGui::Text("Alignment    %9u B", ubo.alignment);
                        ImGui::Text("Data         %9u B", ubo.dataBytes);
                        ImGui::Text("Padding      %9u B", ubo.paddingBytes);
                        ImGui::Text("%.1f / %.0f KiB  %.1f%%", ubo.usedBytes() / 1024.0,
                                    ubo.capacity / 1024.0, 100.0 * ubo.usedBytes() / ubo.capacity);
                    }
                    if (showQueue)
                    {
                        ImGui::Separator();
                        Sandbox::UI::DrawQueueStats(s.queue, _sort);
                    }
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(showQueue ? 3 : 2);
        }

      private:
        std::optional<RenderStats> _latest;
        std::optional<double> _gpu;
        bool _hasInterval{};
        double _sort{}, _sortSum{}, _cpu{}, _nextRefresh{}, _cpuSum{}, _gpuSum{};
        uint32_t _cpuCount{}, _gpuCount{};
    };
} // namespace Eugenix::Vulkan
