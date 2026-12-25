#pragma once

#include <cmath>
#include <cstdio>
#include <imgui.h>
#include "GpuFrameHistory.h"

namespace Eugenix::Vulkan::Timeline
{
    constexpr ImU32 graphics = IM_COL32(93, 196, 241, 255);
    constexpr ImU32 compute = IM_COL32(248, 182, 88, 255);
    constexpr ImU32 spike = IM_COL32(254, 118, 94, 255);
    constexpr ImU32 highlight = IM_COL32(116, 244, 191, 255);
    constexpr ImU32 background = IM_COL32(19, 28, 38, 255);

    inline void delta(double ms)
    {
        const auto color = ms > 0 ? spike : ms < 0 ? highlight : IM_COL32(184, 197, 212, 255);
        if (std::abs(ms) < .0005)
            ImGui::TextDisabled(" 0.000");
        else
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color), "%+.3f", ms);
    }

    template <class Frame> void plot(History<Frame>& history)
    {
        const auto& frames = history.frames();
        const auto& stats = history.stats();
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
        constexpr float height = 88;
        const float step = width / frames.size();
        const float bottom = origin.y + height;
        const float scale = (height - 10) / float(std::max(.001, stats.maximum));
        ImGui::InvisibleButton("##FrameHistory", {width, height});
        draw->AddRectFilled(origin, {origin.x + width, bottom}, background, 3);

        const bool hover = ImGui::IsItemHovered();
        const float mouse = ImGui::GetMousePos().x;
        const size_t cursor = size_t(std::clamp((mouse - origin.x) / step, 0.f, float(frames.size() - 1)));
        if (ImGui::IsItemClicked())
        {
            if (ImGui::GetIO().KeyShift)
                history.pin(cursor);
            else
                history.select(cursor);
        }
        const auto* reference = history.reference();
        for (size_t i = 0; i < frames.size(); ++i)
        {
            auto& frame = frames[i];
            const float x = origin.x + i * step;
            const float right = x + std::max(1.f, step - 1);
            const float top = bottom - std::max(2.f, float(frame.gpuMs.value_or(0)) * scale);
            auto color = !frame.gpuMs ? IM_COL32(115, 123, 137, 255) :
                         stats.spike(*frame.gpuMs) ? spike : IM_COL32(56, 144, 191, 255);
            if (hover && i == cursor)
                color = graphics;
            if (i == history.index())
                color = highlight;
            draw->AddRectFilled({x, top}, {right, bottom - 1}, color);
            if (frame.gpuMs && stats.spike(*frame.gpuMs))
                draw->AddRectFilled({x, top}, {right, top + 3}, spike);
            if (i == history.index())
                draw->AddLine({(x + right) * .5f, origin.y}, {(x + right) * .5f, top}, highlight);
            if (reference && reference->number == frame.number)
            {
                const float mid = (x + right) * .5f;
                draw->AddTriangleFilled({mid - 5, origin.y}, {mid + 5, origin.y}, {mid, origin.y + 6}, compute);
            }
        }
        if (stats.samples)
        {
            const float y = bottom - float(stats.p50) * scale;
            draw->AddLine({origin.x, y}, {origin.x + width, y}, IM_COL32(233, 244, 255, 170));
        }
        if (hover)
        {
            const auto& frame = frames[cursor];
            ImGui::BeginTooltip();
            ImGui::Text("Frame #%llu   %zu passes", frame.number, frame.rows.size());
            if (frame.gpuMs)
                ImGui::Text("GPU %.3f ms%s", *frame.gpuMs, stats.spike(*frame.gpuMs) ? "   SPIKE" : "");
            else
                ImGui::TextDisabled("GPU timing unavailable");
            ImGui::Text("CPU recording %.3f ms", frame.cpuMs);
            ImGui::TextDisabled("Click to freeze   /   Shift+click to pin reference");
            ImGui::EndTooltip();
        }
    }

    template <class Frame> void controls(History<Frame>& history)
    {
        const auto& frames = history.frames();
        const auto& stats = history.stats();
        const bool shortcuts = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                               ImGui::GetIO().KeyCtrl && !ImGui::GetIO().WantTextInput;
        const auto key = [shortcuts](ImGuiKey code) { return shortcuts && ImGui::IsKeyPressed(code, false); };
        const auto oldIndex = history.index();
        const bool oldPaused = history.paused();
        const bool oldPinned = history.pinned();

        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(graphics), "GPU HISTORY    %zu / %zu",
                           frames.size(), history.capacity);
        ImGui::SameLine();
        if (stats.samples)
        {
            ImGui::Text("  P50 %.3f    P95 %.3f    Max %.3f ms", stats.p50, stats.p95, stats.maximum);
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(spike), "  Spikes > 1.5x P50");
        }
        else
            ImGui::TextDisabled("GPU timing unavailable");
        ImGui::SameLine();
        ImGui::TextDisabled("   Click to freeze  /  Shift+click to pin");

        plot(history);
        if (ImGui::Button(history.paused() ? "Resume" : "Freeze", {62, 0}))
        {
            if (history.paused())
                history.resume();
            else
                history.select(history.index());
        }
        if (key(ImGuiKey_End))
            history.resume();
        ImGui::SameLine();
        if ((ImGui::Button("<") || key(ImGuiKey_PageUp)) && history.index())
            history.select(history.index() - 1);
        ImGui::SameLine();
        if (ImGui::Button(">") || key(ImGuiKey_PageDown))
            history.select(history.index() + 1);
        ImGui::SameLine();
        ImGui::BeginDisabled(!stats.samples);
        if (ImGui::Button("Peak") || (stats.samples && key(ImGuiKey_Home)))
            history.select(stats.peak);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Pin") || key(ImGuiKey_Insert))
            history.pin(history.index());
        ImGui::SameLine();
        ImGui::BeginDisabled(!history.pinned());
        if (ImGui::Button("Auto"))
            history.automatic();
        ImGui::EndDisabled();
        ImGui::SameLine();
        auto& current = history.selected();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(highlight), "#%llu", current.number);
        if (current.gpuMs)
        {
            ImGui::SameLine();
            ImGui::Text("GPU %.3f ms", *current.gpuMs);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("CPU record %.3f ms", current.cpuMs);
        if (auto* ref = history.reference())
        {
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(compute), "vs %s #%llu",
                               history.pinned() ? "pin" : "P50", ref->number);
            if (current.gpuMs && ref->gpuMs)
            {
                ImGui::SameLine();
                delta(*current.gpuMs - *ref->gpuMs);
            }
        }
        if (oldIndex != history.index() || oldPaused != history.paused() || oldPinned != history.pinned())
        {
            std::printf("GPU timeline %s frame=%llu count=%zu reference=%s\n",
                        history.paused() ? "frozen" : "live", current.number, frames.size(),
                        history.pinned() ? "pinned" : "auto");
            std::fflush(stdout);
        }
    }

    // Relative to the first recorded pass. Leave uncovered intervals visible between timestamps.
    template <class Frame> void passes(const Frame& frame, size_t& selected)
    {
        if (frame.spanMs <= 0)
            return;
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
        const float scale = float(width / frame.spanMs);
        constexpr float height = 20;
        ImGui::InvisibleButton("##PassTimeline", {width, height});
        draw->AddRectFilled(origin, {origin.x + width, origin.y + height}, background);
        for (size_t i = 0; i < frame.rows.size(); ++i)
        {
            const auto& row = frame.rows[i];
            const float start = origin.x + float(row.startMs) * scale;
            const float finish = start + float(row.ms.value_or(0)) * scale;
            if (finish <= start)
                continue;
            const ImVec2 a{start, origin.y}, b{finish, origin.y + height};
            if (ImGui::IsItemHovered() && ImGui::IsMouseHoveringRect(a, b))
            {
                ImGui::SetTooltip("%02zu   %s%s\n%.4f - %.4f ms   /   %.4f ms", i + 1, row.name.c_str(),
                                  row.suffix.c_str(), row.startMs, row.startMs + *row.ms, *row.ms);
                if (ImGui::IsItemClicked())
                    selected = i;
            }
            draw->AddRectFilled(a, {finish - std::min(1.f, (finish - start) * .1f), b.y},
                                i == selected ? highlight : row.groups.width ? compute : graphics);
        }
    }
} // namespace Eugenix::Vulkan::Timeline
