#pragma once

#include <cstdio>
#include <optional>
#include <imgui.h>
#include "GraphMemoryComparison.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    class GraphMemoryPanel
    {
        using History = GraphMemoryProfiler;
        using Frame = History::Frame;
        using Block = History::Block;
        using Pool = History::Pool;
        using State = History::State;
        using Action = History::Action;

        static constexpr auto image = IM_COL32(75, 186, 221, 255);
        static constexpr auto buffer = IM_COL32(175, 145, 245, 255);
        static constexpr auto active = IM_COL32(237, 247, 252, 255);
        static constexpr auto budget = IM_COL32(255, 203, 108, 255);
        static constexpr auto eviction = IM_COL32(255, 117, 109, 255);
        static constexpr auto allocation = IM_COL32(97, 227, 181, 255);
        static constexpr auto background = IM_COL32(19, 28, 38, 255);

      public:
        bool visible{};
        GraphMemoryComparison comparison;

        void draw(const History& live)
        {
            if (!visible)
            {
                _frozen.reset();
                return;
            }

            const auto screen = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowPos({std::max(16.f, screen.x - 808.f), 32}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({std::min(780.f, screen.x - 32), std::min(802.f, screen.y - 64)}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints({600, 380}, {FLT_MAX, FLT_MAX});
            ImGui::SetNextWindowBgAlpha(.97f);
            if (ImGui::Begin("Bistro  /  Render Graph Memory", &visible))
            {
                if (live.size())
                    contents(live);
                else
                    ImGui::TextDisabled("Waiting for a managed image or buffer pool.");
            }
            ImGui::End();
        }

      private:
        static double mib(VkDeviceSize bytes) { return double(bytes) / GraphMemoryBudget::MiB; }
        static ImU32 color(const Block& block) { return block.pool == Pool::Images ? image : buffer; }
        static char prefix(const Block& block) { return block.pool == Pool::Images ? 'I' : 'B'; }

        static const char* status(State state)
        {
            return state == State::Active ? "Active" : state == State::Pending ? "In flight" : "Cached";
        }

        static void label(ImU32 tint, const char* text)
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(tint), "%s", text);
        }

        void select(const History& history, size_t index)
        {
            if (!_frozen)
                _frozen = history;
            _index = index;
        }

        void contents(const History& live)
        {
            if (ImGui::Button(_frozen ? "Resume" : "Pause ", {70, 0}))
            {
                if (_frozen)
                    _frozen.reset();
                else
                    select(live, live.size() - 1);
            }
            const auto& history = _frozen ? *_frozen : live;
            if (!_frozen)
                _index = history.size() - 1;
            ImGui::SameLine();
            ImGui::TextDisabled("%s   %zu frames", _frozen ? "Paused" : "Live", history.size());
            ImGui::SameLine();
            int cursor = int(_index);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderInt("##frame", &cursor, 0, int(history.size() - 1), "", ImGuiSliderFlags_AlwaysClamp))
                select(history, size_t(cursor));

            ImGui::Spacing();
            label(image, "Images");
            ImGui::SameLine();
            label(buffer, "Buffers");
            ImGui::SameLine();
            label(active, "Active");
            ImGui::SameLine();
            label(budget, "Budget");
            ImGui::SameLine(0, 24);
            label(allocation, "+ Allocate");
            ImGui::SameLine();
            label(eviction, "- Evict");
            ImGui::SameLine(0, 24);
            ImGui::TextDisabled("Frame peak %.2f MiB", mib(history.totals().peak));
            plot(history);

            const auto& frame = history.at(_index);
            const auto& stats = frame.stats;
            const auto total = stats.resident.total();
            ImGui::Text("Frame %llu   Resident %.2f MiB   Active %.2f MiB", frame.number, mib(total), mib(stats.active.total()));
            ImGui::SameLine();
            if (stats.limit == UINT64_MAX)
                ImGui::TextDisabled("Independent limits");
            else if (total > stats.limit)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(eviction), "Over %.2f MiB", mib(total - stats.limit));
            else
                ImGui::TextDisabled("Budget %.2f MiB   Free %.2f MiB", mib(stats.limit), mib(stats.limit - total));

            if (comparison.controls(frame))
                return;
            ImGui::SeparatorText("Resident blocks");
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(image), "Images %.2f MiB", mib(stats.resident.images));
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(buffer), "Buffers %.2f MiB", mib(stats.resident.buffers));
            ImGui::SameLine();
            ImGui::TextDisabled("Dimmed = cached    Amber = in flight");
            blockMap(frame);
            blockTable(frame);
            ImGui::SeparatorText("Event history");
            ImGui::Checkbox("Evictions only", &_evictionsOnly);
            ImGui::SameLine();
            ImGui::TextDisabled("Through frame %llu    %zu evicted    %.2f MiB freed",
                                frame.number, stats.evictions, mib(stats.freed));
            eventTable(history, frame.number);
        }

        void plot(const History& history)
        {
            const auto pos = ImGui::GetCursorScreenPos();
            const auto width = std::max(1.f, ImGui::GetContentRegionAvail().x);
            constexpr float height = 172;
            ImGui::InvisibleButton("##memoryPlot", {width, height});
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, background, 4);
            VkDeviceSize high = 1;
            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto& stats = history.at(i).stats;
                high = std::max(high, stats.resident.total());
                if (stats.limit != UINT64_MAX)
                    high = std::max(high, stats.limit);
            }

            const float bottom = pos.y + height - 36;
            const float left = pos.x + 53;
            const float step = (width - 61) / float(history.size());
            const auto y = [&](VkDeviceSize value) { return bottom - (height - 50) * float(double(value) / high); };
            for (unsigned i = 0; i <= 4; ++i)
            {
                const auto bytes = (high / 4) * i;
                char tick[32];
                std::snprintf(tick, sizeof(tick), "%.1f", mib(bytes));
                draw->AddText({pos.x + 6, y(bytes) - 6}, IM_COL32(159, 177, 195, 255), tick);
                draw->AddLine({left, y(bytes)}, {pos.x + width - 8, y(bytes)}, IM_COL32(53, 69, 84, 255));
            }
            constexpr auto muted = IM_COL32(159, 177, 195, 255);
            draw->AddText({pos.x + 6, bottom + 16}, muted, "MiB");
            const size_t ticks = std::min<size_t>(4, history.size() - 1);
            for (size_t i = 0; i <= ticks; ++i)
            {
                const auto n = ticks ? i * (history.size() - 1) / ticks : 0;
                char tick[32];
                std::snprintf(tick, sizeof(tick), "#%llu", history.at(n).number);
                const auto w = ImGui::CalcTextSize(tick).x;
                const auto mid = left + (float(n) + .5f) * step;
                const auto x = std::clamp(mid - w * .5f, left, pos.x + width - 8 - w);
                draw->AddText({x, bottom + 16}, muted, tick);
            }
            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto& frame = history.at(i);
                const auto& s = frame.stats;
                const float x = left + step * float(i);
                const float end = x + step;
                const float split = y(s.resident.images);
                draw->AddRectFilled({x, split}, {end, bottom}, IM_COL32(37, 125, 160, 255));
                draw->AddRectFilled({x, y(s.resident.total())}, {end, split}, IM_COL32(137, 101, 206, 255));
                if (frame.added)
                    draw->AddRectFilled({x, bottom + 2}, {x + 3, bottom + 8}, allocation);
                if (frame.evicted)
                    draw->AddRectFilled({x, bottom + 9}, {x + 3, bottom + 15}, eviction);
            }
            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto& s = history.at(i).stats;
                const auto& prev = history.at(i ? i - 1 : 0).stats;
                const float x = left + step * float(i);
                draw->AddLine({x, y(prev.active.total())}, {x + step, y(s.active.total())}, active, 1.6f);
                if (s.limit != UINT64_MAX)
                    draw->AddLine({x, y(s.limit)}, {x + step, y(s.limit)}, budget, 2);
            }
            const bool hover = ImGui::IsItemHovered();
            const float mouse = (ImGui::GetIO().MousePos.x - left) / step;
            const size_t index = hover ? size_t(std::clamp(mouse, 0.f, float(history.size() - 1))) : _index;
            if (ImGui::IsItemClicked())
                select(history, index);
            const float x = left + (float(index) + .5f) * step;
            draw->AddLine({x, pos.y + 3}, {x, bottom + 15}, active);
            if (hover)
            {
                const auto& frame = history.at(index);
                const auto& s = frame.stats;
                ImGui::BeginTooltip();
                ImGui::Text("Frame %llu    Click to pause", frame.number);
                ImGui::Text("Resident %.2f MiB    Active %.2f MiB", mib(s.resident.total()), mib(s.active.total()));
                if (s.limit != UINT64_MAX)
                    ImGui::Text("Budget %.2f MiB", mib(s.limit));
                ImGui::Text("Allocated %.2f MiB    Evicted %.2f MiB", mib(frame.added), mib(frame.evicted));
                ImGui::EndTooltip();
            }
        }

        static void blockTooltip(const Block& block)
        {
            ImGui::BeginTooltip();
            ImGui::Text("%c%llu   %s   %llu bytes", prefix(block), block.id, status(block.state), block.bytes);
            if (block.owners)
            {
                ImGui::SeparatorText("Last bindings   /   overlapping ranges share memory");
                for (const auto& b : *block.owners)
                    ImGui::Text("%-18s  [%llu, %llu)   #%zu %s -> #%zu %s", b.name.c_str(), b.offset,
                                b.offset + b.bytes, b.first + 1, b.beginPass.c_str(), b.last + 1, b.endPass.c_str());
            }
            ImGui::EndTooltip();
        }

        static void blockMap(const Frame& frame)
        {
            const auto start = ImGui::GetCursorScreenPos();
            auto* draw = ImGui::GetWindowDrawList();
            const auto width = ImGui::GetContentRegionAvail().x;
            const auto total = frame.stats.resident.total();
            ImGui::InvisibleButton("##blocks", {width, 30});
            draw->AddRectFilled(start, {start.x + width, start.y + 30}, background, 3);
            if (!total)
                return;
            float x = start.x;
            const auto mouse = ImGui::GetIO().MousePos.x;
            for (const auto& block : *frame.blocks)
            {
                const float end = x + width * float(double(block.bytes) / total);
                const bool hover = ImGui::IsItemHovered() && mouse >= x && mouse < end;
                const auto tint = block.state == State::Pending ? budget : color(block);
                const auto fill = block.state == State::Cached ? (tint & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 130) : tint;
                draw->AddRectFilled({x, start.y}, {end, start.y + 30}, fill);
                draw->AddLine({x, start.y}, {x, start.y + 30}, background);
                char name[32];
                std::snprintf(name, sizeof(name), "%c%llu", prefix(block), block.id);
                const auto size = ImGui::CalcTextSize(name);
                if (end - x > size.x + 6)
                    draw->AddText({(x + end - size.x) * .5f, start.y + (30 - size.y) * .5f},
                                  block.state == State::Cached ? active : background, name);
                if (hover)
                {
                    draw->AddRect({x, start.y}, {end, start.y + 30}, active);
                    blockTooltip(block);
                }
                x = end;
            }
        }

        static constexpr auto tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;

        static void blockTable(const Frame& frame)
        {
            if (!ImGui::BeginTable("Blocks", 6, tableFlags, {0, 130}))
                return;
            ImGui::TableSetupScrollFreeze(0, 1);
            for (auto heading : {"ID", "Pool", "State", "Bytes", "Binding", "Layout"})
                ImGui::TableSetupColumn(heading);
            ImGui::TableHeadersRow();
            for (const auto& block : *frame.blocks)
            {
                const bool heap = block.pool == Pool::Images;
                ImGui::TableNextColumn();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color(block)), "%c%llu", prefix(block), block.id);
                if (ImGui::IsItemHovered())
                    blockTooltip(block);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(heap ? "Images" : "Buffers");
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(status(block.state));
                ImGui::TableNextColumn();
                ImGui::Text("%llu", block.bytes);
                ImGui::TableNextColumn();
                if (block.slot == SIZE_MAX)
                    ImGui::TextDisabled("-");
                else
                    ImGui::Text("%s %zu", heap ? "Heap" : "Slot", block.slot);
                ImGui::TableNextColumn();
                ImGui::Text("%s %zu", heap ? "Regions" : "Allocs", block.count);
            }
            ImGui::EndTable();
        }

        void eventTable(const History& history, uint64_t through)
        {
            if (!ImGui::BeginTable("Events", 5, tableFlags, {0, std::max(100.f, ImGui::GetContentRegionAvail().y)}))
                return;
            ImGui::TableSetupScrollFreeze(0, 1);
            for (auto heading : {"Frame", "Event", "ID", "Pool", "Bytes"})
                ImGui::TableSetupColumn(heading);
            ImGui::TableHeadersRow();
            const auto& events = history.events();
            for (auto it = events.rbegin(); it != events.rend(); ++it)
            {
                if (it->frame > through || (_evictionsOnly && it->action != Action::Evict))
                    continue;
                ImGui::TableNextColumn();
                const auto index = size_t(it->frame - history.at(0).number);
                if (index < history.size() && history.at(index).number == it->frame)
                {
                    char name[64];
                    std::snprintf(name, sizeof(name), "%llu##%zu", it->frame, size_t(it - events.rbegin()));
                    if (ImGui::Selectable(name, false, ImGuiSelectableFlags_SpanAllColumns))
                        select(history, index);
                }
                else
                    ImGui::TextDisabled("%llu", it->frame);
                ImGui::TableNextColumn();
                switch (it->action)
                {
                case Action::Allocate: label(allocation, "Allocate"); break;
                case Action::Evict: label(eviction, "Evict"); break;
                case Action::Reset: label(budget, "Reset"); break;
                case Action::Cache: ImGui::TextDisabled("Cache"); break;
                case Action::Reuse: label(active, "Reuse"); break;
                }
                ImGui::TableNextColumn();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color(it->block)), "%c%llu", prefix(it->block), it->block.id);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(it->block.pool == Pool::Images ? "Images" : "Buffers");
                ImGui::TableNextColumn();
                ImGui::Text("%llu", it->block.bytes);
            }
            ImGui::EndTable();
        }

        std::optional<History> _frozen;
        size_t _index{};
        bool _evictionsOnly{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
