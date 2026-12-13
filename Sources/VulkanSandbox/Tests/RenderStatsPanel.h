#pragma once

#include <imgui.h>
#include "RenderStats.h"

namespace Eugenix::Vulkan
{
    class RenderStatsPanel
    {
      public:
        bool visible = true;

        // Publish counts for the last completed submission. Average timings to keep them readable.
        void publish(const RenderStats& frame)
        {
            _latest = frame;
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
                if (_gpuCount)
                    _gpu = _gpuSum / _gpuCount;
                else
                    _gpu.reset();
            }
            if (now >= _nextRefresh)
            {
                _hasInterval = true;
                _cpuSum = _gpuSum = 0;
                _cpuCount = _gpuCount = 0;
                _nextRefresh = now + 0.25;
            }
        }

        void draw(bool timestamps)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
                visible = !visible;
            if (!visible)
                return;

            const auto& viewport = *ImGui::GetMainViewport();
            ImGui::SetNextWindowPos({viewport.WorkPos.x + viewport.WorkSize.x - 12, viewport.WorkPos.y + 12},
                                    ImGuiCond_Always, {1, 0});
            ImGui::SetNextWindowBgAlpha(0.86f);
            constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoFocusOnAppearing;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12, 10});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
            if (ImGui::Begin("##RenderStats", nullptr, flags))
            {
                ImGui::TextColored({0.52f, 0.85f, 1, 1}, "RENDER STATS");
                ImGui::SameLine(158);
                ImGui::TextDisabled("[F3]");
                ImGui::Separator();

                const auto fps = ImGui::GetIO().Framerate;
                ImGui::Text("%5.0f FPS     %7.2f ms", fps, fps > 0 ? 1000.f / fps : 0.f);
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
                    ImGui::Text("Pipeline binds %9u", s.pipelineBinds);
                    ImGui::Text("Set binds      %9u", s.descriptorSets);
                    ImGui::Text("Sampled images %9u", s.sampledImages);
                    ImGui::Text("UBO binds      %9u", s.uniformBuffers);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
        }

      private:
        std::optional<RenderStats> _latest;
        std::optional<double> _gpu;
        bool _hasInterval{};
        double _cpu{}, _nextRefresh{}, _cpuSum{}, _gpuSum{};
        uint32_t _cpuCount{}, _gpuCount{};
    };
} // namespace Eugenix::Vulkan
