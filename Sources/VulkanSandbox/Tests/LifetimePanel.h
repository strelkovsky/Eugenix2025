#pragma once

#include "RenderGraphPanel.h"
#include "ResourceLifetime.h"

namespace Eugenix::Vulkan
{
    class LifetimePanel
    {
        using Frame = ResourceHistory::Frame;
        using Span = ResourceLifetime::Span;
        static constexpr auto none = RenderGraph::none;
        static constexpr ImVec4 purple{.82f, .66f, 1, 1};
        static constexpr ImVec4 cyan{.39f, .84f, 1, 1}, gold{1, .77f, .4f, 1}, mint{.44f, .92f, .73f, 1};

      public:
        bool open{};
        std::string historyName;

        void select(std::string name = {})
        {
            _name = std::move(name);
            _mode = _name.empty() ? 0 : 6;
            _filter.Clear();
            _frame = _node = none;
            _focus = _scroll = open = true;
        }

        void reset()
        {
            _model = {};
            _frame = _node = none;
            _rows.clear();
        }

        void draw(const ResourceHistory& history, int& cursor, bool& paused, RenderGraphPanel& graph, auto toolbar)
        {
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1260.f, size.x - 24), std::min(730.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            if (_focus)
                ImGui::SetNextWindowFocus();
            _focus = false;
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.052f, .075f, .105f, 1));
            if (ImGui::Begin("GPU Resource Lifetime Analysis    [Ctrl+L]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!history.size())
                    ImGui::TextDisabled("Waiting for a full frame...");
                else
                {
                    toolbar();
                    const auto& f = history.at(cursor);
                    if (_frame != f.calls.number)
                        update(f);
                    if (!paused || _node >= _model.graph.nodes.size())
                        _node = none;
                    controls(f, paused);
                    const auto selected = filter(f);
                    timeline(f, selected, paused);
                    if (selected != none)
                        details(f, _model.spans[selected], graph, paused);
                    else
                        ImGui::TextDisabled("No matching resources in this frame.");
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        ResourceLifetime _model;
        ImGuiTextFilter _filter;
        std::vector<size_t> _rows;
        std::string _name;
        uint64_t _frame = none;
        size_t _node = none;
        int _mode{};
        bool _focus{}, _scroll{};

        static double mib(uint64_t bytes) { return double(bytes) / 1048576.; }

        static bool key(ImGuiKey code)
        {
            return ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                   !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(code, false);
        }

        void update(const Frame& f)
        {
            const bool initial = _frame == none;
            _frame = f.calls.number;
            _node = none;
            _model.build(f);
            if (!initial && _frame != 8)
                return;
            std::printf("GPU lifetime: frame=%llu nodes=%zu catalog=%llu peak=%llu eligible=%llu groups=%zu "
                        "savings=%llu untracked=%zu omitted=%zu\n", _frame, _model.graph.nodes.size(), _model.catalog,
                        _model.peak, _model.eligible, _model.groups, _model.savings, _model.untracked, f.omitted);
            size_t logged = 0;
            for (const auto& s : _model.spans)
                if (s.used() && (++logged <= 8 || s.name == _name || f.items.at(s.name).transientFormat ||
                                 f.items.at(s.name).bindingBytes))
                    std::printf("  Lifetime %s nodes=%zu..%zu slot=%zu external=%d unknown=%d allocation=%llu shared=%d offset=%llu binding=%llu\n", s.name.c_str(),
                                s.first + 1, s.last + 1, _model.candidate(s) ? s.slot + 1 : 0, s.external, s.unknown,
                                f.items.at(s.name).allocation, s.shared, f.items.at(s.name).bindingOffset,
                                f.items.at(s.name).bindingBytes);
            std::fflush(stdout);
        }

        void controls(const Frame& f, bool& paused)
        {
            ImGui::TextColored(cyan, "Catalog  %.2f MiB", mib(_model.catalog));
            ImGui::SameLine();
            ImGui::TextColored(gold, "   Live peak  %.2f MiB", mib(_model.peak));
            ImGui::SameLine();
            if (f.omitted)
                ImGui::TextDisabled("   Partial trace / alias estimates disabled");
            else
                ImGui::TextColored(mint, "   Eligible  %.2f MiB    |    %zu alias groups    |    Potential savings  %.2f MiB",
                                   mib(_model.eligible), _model.groups, mib(_model.savings));
            ImGui::SetNextItemWidth(145);
            ImGui::Combo("##Kind", &_mode, "Used\0Temporary\0Alias candidates\0Images\0Buffers\0Unobserved\0All resources\0Shared memory\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(185);
            if (ImGui::InputTextWithHint("##Search", "Filter resources...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
            ImGui::SameLine();
            if (ImGui::Button("At peak") && _model.peakNode != none)
            {
                _node = _model.peakNode;
                paused = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("All nodes"))
                _node = none;
            ImGui::SameLine();
            const auto id = _node == none ? _model.peakNode : _node;
            if (id != none)
                ImGui::Text("%s N%zu  %s  (%.2f MiB)", _node == none ? "Peak" : "Live at", id + 1,
                            _model.graph.nodes[id].name.c_str(), mib(_model.liveBytes[id]));
            ImGui::TextDisabled("Click a column to freeze and filter   /   %zu untracked",
                                _model.untracked);
            ImGui::SameLine();
            ImGui::TextColored(cyan, "   Temporary");
            ImGui::SameLine();
            ImGui::TextColored(mint, "   Alias candidate");
            ImGui::SameLine();
            ImGui::TextColored(purple, "   Shared memory");
            ImGui::SameLine();
            ImGui::TextColored(gold, "   Write");
            ImGui::SameLine();
            ImGui::TextUnformatted("  Read");
        }

        size_t filter(const Frame& f)
        {
            _rows.clear();
            size_t selected = none;
            for (size_t i = 0; i < _model.spans.size(); ++i)
            {
                const auto& s = _model.spans[i];
                const auto& item = f.items.at(s.name);
                if ((_node != none && !s.live(_node)) || !_filter.PassFilter(s.name.c_str()) ||
                    (_mode == 0 && !s.used()) || (_mode == 1 && !item.transientFormat) ||
                    (_mode == 2 && !_model.candidate(s)) || (_mode == 3 && !item.image) ||
                    (_mode == 4 && item.image) || (_mode == 5 && s.used()) || (_mode == 7 && !s.shared))
                    continue;
                _rows.push_back(i);
                if (s.name == _name)
                    selected = i;
            }
            if (_mode == 2)
                std::stable_sort(_rows.begin(), _rows.end(), [&](size_t a, size_t b)
                {
                    return _model.spans[a].slot < _model.spans[b].slot;
                });
            if (selected == none && !_rows.empty())
            {
                auto it = std::ranges::find_if(_rows, [&](size_t i) { return _model.spans[i].shared; });
                if (it == _rows.end())
                    it = std::ranges::find_if(_rows, [&](size_t i) { return _model.candidate(_model.spans[i]); });
                selected = it == _rows.end() ? _rows.front() : *it;
                _name = _model.spans[selected].name;
            }
            return selected;
        }

        void chart(const Span* span, ImU32 color, bool& paused)
        {
            const auto count = _model.liveBytes.size();
            if (!count)
                return;
            const auto p = ImGui::GetCursorScreenPos();
            const auto w = std::max(1.f, ImGui::GetContentRegionAvail().x);
            const auto h = span ? ImGui::GetTextLineHeight() : 46.f;
            const auto step = w / float(count);
            const auto x = [&](size_t i) { return p.x + step * float(i); };
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(p, {p.x + w, p.y + h}, IM_COL32(23, 36, 51, 255));
            if (!span)
            {
                for (size_t i = 0; i < count; ++i)
                {
                    const auto y = h * float(_model.liveBytes[i]) / float(std::max<uint64_t>(1, _model.peak));
                    draw->AddRectFilled({x(i), p.y + h - y}, {x(i + 1) - std::min(1.f, step * .1f), p.y + h},
                                        ImGui::GetColorU32(i == _model.peakNode ? gold : cyan));
                }
            }
            else if (span->used())
            {
                draw->AddRectFilled({x(span->first), p.y + 2}, {x(span->last + 1), p.y + h - 2}, color, 2);
                if (step >= 5)
                    for (size_t i = span->first; i <= span->last; ++i)
                    {
                        const auto& node = _model.graph.nodes[i];
                        const float mid = x(i) + step * .5f;
                        if (node.writes.contains(span->name))
                            draw->AddRectFilled({mid - 2, p.y}, {mid + 2, p.y + 5}, IM_COL32(255, 171, 53, 255));
                        if (node.reads.contains(span->name))
                            draw->AddRectFilled({mid - 2, p.y + h - 5}, {mid + 2, p.y + h}, IM_COL32_WHITE);
                    }
            }
            if (_node != none)
                draw->AddRect({x(_node), p.y}, {x(_node + 1), p.y + h}, IM_COL32_WHITE);
            ImGui::InvisibleButton("##Nodes", {w, h});
            if (!ImGui::IsItemHovered())
                return;
            const auto id = std::min(count - 1, size_t(std::max(0.f, ImGui::GetIO().MousePos.x - p.x) / step));
            const auto& node = _model.graph.nodes[id];
            ImGui::BeginTooltip();
            ImGui::Text("N%zu   %s   /   %.2f MiB live", id + 1, node.name.c_str(), mib(_model.liveBytes[id]));
            if (span)
            {
                const bool reads = node.reads.contains(span->name), writes = node.writes.contains(span->name);
                ImGui::Text("%s   /   %s", span->name.c_str(), node.unknown.contains(span->name) ? "Storage?" :
                            reads && writes ? "Read + write" : reads ? "Read" : writes ? "Write" :
                            span->live(id) ? "Held" : "Outside interval");
            }
            ImGui::EndTooltip();
            if (ImGui::IsItemClicked())
            {
                _node = _node == id ? none : id;
                paused = true;
                if (span && span->live(id))
                    _name = span->name;
            }
        }

        void timeline(const Frame& f, size_t selected, bool& paused)
        {
            const float height = std::max(128.f, ImGui::GetContentRegionAvail().y - 105.f);
            if (!ImGui::BeginTable("Lifetimes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                   ImGuiTableFlags_BordersInnerV, {0, height}))
                return;
            constexpr auto fixed = ImGuiTableColumnFlags_WidthFixed;
            ImGui::TableSetupColumn("Resource", fixed, std::min(230.f, ImGui::GetWindowWidth() * .28f));
            ImGui::TableSetupColumn("Size", fixed, 87);
            ImGui::TableSetupColumn("Nodes", fixed, 72);
            ImGui::TableSetupColumn("First to last use", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupScrollFreeze(0, 2);
            ImGui::TableHeadersRow();
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(cyan, "Live ranges");
            ImGui::TextDisabled("%zu resources shown", _rows.size());
            ImGui::TableNextColumn();
            ImGui::TextColored(gold, "%.2f MiB", mib(_model.peak));
            ImGui::TableNextColumn();
            ImGui::Text("%zu", _model.liveBytes.size());
            ImGui::TableNextColumn();
            chart(nullptr, 0, paused);
            ImGuiListClipper clipper;
            clipper.Begin(int(_rows.size()));
            if (_scroll && selected != none)
                clipper.IncludeItemByIndex(int(std::ranges::find(_rows, selected) - _rows.begin()));
            while (clipper.Step())
            {
                for (int j = clipper.DisplayStart; j < clipper.DisplayEnd; ++j)
                {
                    const auto& s = _model.spans[_rows[j]];
                    const auto& item = f.items.at(s.name);
                    ImGui::PushID(j);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (ImGui::Selectable(s.name.c_str(), _rows[j] == selected))
                        _name = s.name;
                    if (_scroll && _rows[j] == selected)
                        ImGui::SetScrollHereY();
                    ImGui::TableNextColumn();
                    const auto bytes = item.liveBytes();
                    if (!bytes || !item.allocation)
                        ImGui::TextDisabled("?");
                    else if (bytes < 1024)
                        ImGui::Text("%llu B", bytes);
                    else if (bytes < 1048576)
                        ImGui::Text("%.1f KiB", double(bytes) / 1024.);
                    else
                        ImGui::Text("%.2f MiB", mib(bytes));
                    ImGui::TableNextColumn();
                    if (s.used())
                        ImGui::Text("%zu - %zu", s.first + 1, s.last + 1);
                    ImGui::TableNextColumn();
                    const auto color = s.shared ? purple : _model.candidate(s) ? mint :
                                       item.transientFormat ? cyan : ImVec4(.44f, .53f, .67f, 1);
                    chart(&s, ImGui::GetColorU32(color), paused);
                    ImGui::PopID();
                }
            }
            _scroll = false;
            ImGui::EndTable();
        }

        void details(const Frame& f, const Span& s, RenderGraphPanel& graph, bool& paused)
        {
            const auto& item = f.items.at(s.name);
            ImGui::Separator();
            if (ImGui::Button("History  Ctrl+O") || key(ImGuiKey_O))
            {
                paused = true;
                historyName = s.name;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!s.used());
            if ((ImGui::Button("Graph  Ctrl+Enter") || key(ImGuiKey_Enter)) && s.used())
            {
                paused = true;
                graph.select(s.name, _model.graph.nodes[s.first].pass);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("%s   /   %s   /   Allocation #%llu   /   %llu B", s.name.c_str(),
                        item.image ? "Image" : "Buffer", item.allocation, item.bytes);
            if (s.used())
                ImGui::Text("N%zu  %s    ->    N%zu  %s", s.first + 1, _model.graph.nodes[s.first].name.c_str(),
                            s.last + 1, _model.graph.nodes[s.last].name.c_str());
            if (item.image && item.bindingBytes)
                ImGui::TextDisabled("Image binding [%llu, %llu)", item.bindingOffset, item.bindingOffset + item.bindingBytes);
            if (s.shared)
            {
                std::string names;
                for (const auto& other : _model.spans)
                    if (other.shared && f.items.at(other.name).allocation == item.allocation &&
                        (!item.image || f.items.at(other.name).bindingOffset == item.bindingOffset))
                        names += (names.empty() ? "" : "  /  ") + other.name;
                ImGui::TextColored(purple, "Shared allocation #%llu   /   %s", item.allocation, names.c_str());
            }
            else if (_model.candidate(s))
            {
                const auto& slot = _model.slots[s.slot];
                std::string names;
                for (auto i : slot.members)
                    names += (names.empty() ? "" : "  ->  ") + _model.spans[i].name;
                ImGui::TextColored(mint, "Slot %zu   /   %.2f MiB   /   Save %.2f MiB   /   %s",
                                   s.slot + 1, mib(slot.bytes), mib(slot.saved), names.c_str());
            }
            else
                ImGui::TextDisabled("Aliasing: %s", f.omitted ? "Partial trace" : !s.used() ? "No observed use" :
                    !item.allocation || !item.bytes ? "Unknown allocation" :
                    s.unknown ? "Unknown storage access" : s.external ? "Reads external contents" :
                    !item.transientFormat ? "Outside temporary color targets" : "No matching disjoint interval");
            ImGui::TextDisabled("Observed accesses only. Single-frame estimates exclude GPU overlap. Allocations stay unchanged.");
        }
    };
} // namespace Eugenix::Vulkan
