#pragma once

#include <cstdio>
#include <imgui.h>
#include "Render/Vulkan/GraphHeapAnalysis.h"
#include "Render/Vulkan/GraphMemoryCapture.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    class GraphHeapPanel
    {
        using Analysis = GraphHeapAnalysis;
        using Kind = Analysis::Kind;
        using Row = Analysis::Row;
        using State = Analysis::State;
        using Frame = GraphMemoryProfiler::Frame;
        static constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;

      public:
        static void print(const Frame& frame)
        {
            Analysis analysis;
            analysis.update(frame.blocks);
            const auto& t = analysis.totals;
            std::printf("Bistro graph heaps | frame=%llu active=%llu covered=%llu unused=%llu unknown=%llu "
                        "idleRegions=%llu slack=%llu padding=%llu projected=%llu repack=%llu cached=%llu pending=%llu\n",
                        frame.number, t.active, t.covered, t.unused, t.unknown, t.idleRegions, t.slack, t.padding,
                        t.projected, t.repack, t.cached, t.pending);
        }

        void draw(const Frame* before, const Frame& after, bool sameRun = false)
        {
            _a.update(before ? before->blocks : nullptr);
            _b.update(after.blocks);
            ImGui::SeparatorText("Heap utilization   /   MiB");
            if (ImGui::BeginTable("Heap totals", 8, flags))
            {
                for (auto title : {"Frame", "Active", "Covered", "Unused", "Unknown", "Repack est.", "Cached", "In flight"})
                    ImGui::TableSetupColumn(title);
                ImGui::TableHeadersRow();
                if (before)
                    summary("A", _a.totals);
                summary(before ? "B" : "Selected", _b.totals);
                if (before)
                    summary("B - A", _b.totals, &_a.totals);
                ImGui::EndTable();
            }
            if (before)
            {
                if (ImGui::RadioButton("A", _showA))
                    _showA = true;
                ImGui::SameLine();
                if (ImGui::RadioButton("B", !_showA))
                    _showA = false;
                ImGui::SameLine();
            }
            const auto& view = before && _showA ? _a : _b;
            const auto& stats = view.totals;
            if (stats.projected)
                ImGui::TextDisabled("Active images   /   Idle regions %.2f   Slack %.2f   Padding %.2f MiB",
                                    mib(stats.idleRegions), mib(stats.slack), mib(stats.padding));
            else
                ImGui::TextDisabled("No active image layouts for a repack estimate");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Repack estimates a rebuild of %.2f MiB of active image heaps.\n"
                                  "Keeps region order and alignment. No live allocations are moved.\n"
                                  "Only cached blocks are eligible for whole-block eviction.", mib(stats.projected));
            if (view.rows.empty())
            {
                ImGui::TextDisabled("No resident blocks.");
                return;
            }
            auto it = std::ranges::find_if(view.rows, [&](const Row& row)
            {
                return _id == row.block->id && _pool == row.block->pool && _allocation == row.allocation;
            });
            size_t selected = it == view.rows.end() ? 0 : size_t(it - view.rows.begin());
            const float available = ImGui::GetContentRegionAvail().y;
            const float tableHeight = (float(view.rows.size()) + 1.5f) *
                                      (ImGui::GetTextLineHeight() + 2 * ImGui::GetStyle().CellPadding.y);
            if (ImGui::BeginTable("Allocations", 8, flags | ImGuiTableFlags_ScrollY,
                                  {0, std::clamp(std::min(tableHeight, available * .48f), 90.f, 206.f)}))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                for (auto title : {"Block", "State", "Bytes", "Used %", "Unused", "Max gap", "Frag %", "Repack est."})
                    ImGui::TableSetupColumn(title);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(int(view.rows.size()));
                while (clipper.Step())
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        const auto& row = view.rows[i];
                        ImGui::TableNextColumn();
                        char name[64];
                        if (!row.image() && row.block->count > 1 && row.block->layout)
                            std::snprintf(name, sizeof(name), "B%llu.%zu", row.block->id, row.allocation + 1);
                        else
                            std::snprintf(name, sizeof(name), "%c%llu", row.image() ? 'I' : 'B', row.block->id);
                        if (ImGui::Selectable(name, selected == size_t(i), ImGuiSelectableFlags_SpanAllColumns))
                        {
                            selected = size_t(i);
                            _id = row.block->id;
                            _pool = row.block->pool;
                            _allocation = row.allocation;
                        }
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                            ImGui::SetTooltip("Used = union of binding ranges / allocation size.\n"
                                              "Frag = 1 - largest gap / unused bytes.\n"
                                              "Cached and pending rows show the last known bindings.");
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(GraphMemoryCapture::state(row.block->state));
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", row.bytes);
                        if (!row.known())
                        {
                            for (int j = 0; j < 5; ++j)
                                missing();
                            continue;
                        }
                        ImGui::TableNextColumn();
                        if (row.unused() && row.utilization() >= 99.995)
                            ImGui::TextUnformatted(">99.99");
                        else
                            ImGui::Text("%.2f", row.utilization());
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", row.unused());
                        if (row.spans.empty())
                        {
                            missing();
                            missing();
                        }
                        else
                        {
                            ImGui::TableNextColumn();
                            ImGui::Text("%llu", row.largest);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f", row.fragmentation());
                        }
                        if (row.canProject())
                        {
                            ImGui::TableNextColumn();
                            ImGui::Text("%llu", row.repack);
                        }
                        else
                            missing();
                    }
                ImGui::EndTable();
            }
            const auto& row = view.rows[selected];
            const auto& opposite = _showA ? _b : _a;
            const auto* other = before && sameRun ? matching(opposite, row) : nullptr;
            details(row, other, _showA ? "B" : "A");
        }

      private:
        static void missing()
        {
            ImGui::TableNextColumn();
            ImGui::TextDisabled("-");
        }

        static double mib(VkDeviceSize bytes) { return double(bytes) / GraphMemoryBudget::MiB; }

        static void summary(const char* label, const Analysis::Totals& t, const Analysis::Totals* from = nullptr)
        {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            const auto value = [&](VkDeviceSize Analysis::Totals::*field)
            {
                ImGui::TableNextColumn();
                if (from)
                    ImGui::Text("%+.2f", mib(t.*field) - mib(from->*field));
                else
                    ImGui::Text("%.2f", mib(t.*field));
            };
            using T = Analysis::Totals;
            value(&T::active);
            value(&T::covered);
            value(&T::unused);
            value(&T::unknown);
            if (t.projected && (!from || from->projected))
                value(&T::repack);
            else
                missing();
            value(&T::cached);
            value(&T::pending);
        }

        static const Row* matching(const Analysis& view, const Row& row)
        {
            for (const auto& candidate : view.rows)
                if (candidate.block->pool == row.block->pool && candidate.block->id == row.block->id &&
                    candidate.allocation == row.allocation)
                    return &candidate;
            return nullptr;
        }

        static void resources(const Row* source, const Analysis::Span& span, const char* side)
        {
            if (!source || !source->known())
                return;
            const auto overlaps = [&](const auto& b)
            {
                return b.allocation == source->allocation && b.offset < span.offset + span.bytes &&
                       span.offset < b.offset + b.bytes;
            };
            const GraphMemoryProfiler::Binding* largest{};
            for (const auto& b : *source->block->owners)
                if (overlaps(b) && (!largest || b.bytes > largest->bytes))
                    largest = &b;
            if (!largest)
                return;
            ImGui::Text("%s%s%s", side, *side ? " / " : "", largest->name.c_str());
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                for (const auto& b : *source->block->owners)
                    if (overlaps(b))
                        ImGui::Text("%s    #%zu %s -> #%zu %s", b.name.c_str(), b.first + 1, b.beginPass.c_str(),
                                    b.last + 1, b.endPass.c_str());
                ImGui::EndTooltip();
            }
        }

        static void details(const Row& row, const Row* other, const char* side)
        {
            if (!row.known() || row.spans.empty())
            {
                ImGui::TextDisabled("Physical ranges unavailable in this capture.");
                return;
            }
            ImGui::Text("Covered %llu B    Gaps %zu    Largest %llu B", row.covered, row.gaps, row.largest);
            if (row.block->state != State::Active)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("Last known bindings");
            }

            constexpr ImU32 colors[]{IM_COL32(53, 176, 171, 255), IM_COL32(244, 148, 79, 255),
                                     IM_COL32(239, 202, 92, 255), IM_COL32(181, 149, 242, 255),
                                     IM_COL32(139, 158, 179, 255)};
            constexpr const char* names[]{"Bound", "Idle region", "Region slack", "Padding", "Unused"};
            const auto start = ImGui::GetCursorScreenPos();
            const auto width = ImGui::GetContentRegionAvail().x;
            ImGui::InvisibleButton("##heapMap", {width, 23});
            auto* draw = ImGui::GetWindowDrawList();
            const auto x = [&](VkDeviceSize offset) { return start.x + width * float(double(offset) / row.bytes); };
            for (const auto& span : row.spans)
            {
                const auto end = span.offset + span.bytes;
                const auto left = x(span.offset), right = x(end);
                draw->AddRectFilled({left, start.y}, {right, start.y + 23}, colors[size_t(span.kind)]);
                if (right - left > 2)
                    draw->AddLine({left, start.y}, {left, start.y + 23}, IM_COL32(35, 44, 58, 255));
                const auto mouse = ImGui::GetIO().MousePos.x;
                if (ImGui::IsItemHovered() && left <= mouse && mouse < right)
                    ImGui::SetTooltip("%s   [%llu, %llu)   %llu B", names[size_t(span.kind)], span.offset, end, span.bytes);
            }
            if (ImGui::BeginTable("Ranges", 5, flags | ImGuiTableFlags_ScrollY,
                                  {0, std::max(90.f, ImGui::GetContentRegionAvail().y)}))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                for (auto title : {"Range", "Offset", "End (exclusive)", "Bytes", "Largest binding"})
                    ImGui::TableSetupColumn(title);
                ImGui::TableHeadersRow();
                for (const auto& span : row.spans)
                {
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colors[size_t(span.kind)]),
                                       "%s", names[size_t(span.kind)]);
                    ImGui::TableNextColumn();
                    ImGui::Text("%llu", span.offset);
                    ImGui::TableNextColumn();
                    ImGui::Text("%llu", span.offset + span.bytes);
                    ImGui::TableNextColumn();
                    ImGui::Text("%llu", span.bytes);
                    ImGui::TableNextColumn();
                    if (span.kind == Kind::Bound)
                        resources(&row, span, "");
                    else
                        resources(other, span, side);
                }
                ImGui::EndTable();
            }
        }

        Analysis _a, _b;
        Analysis::Pool _pool{};
        uint64_t _id{};
        size_t _allocation{};
        bool _showA{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
