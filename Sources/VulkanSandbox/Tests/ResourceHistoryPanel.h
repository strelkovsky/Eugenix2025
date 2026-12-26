#pragma once

#include "LifetimePanel.h"
#include "SyncInspector.h"
#include "ResourceHistory.h"

namespace Eugenix::Vulkan
{
    class ResourceHistoryPanel
    {
        using History = ResourceHistory;
        using Frame = History::Frame;
        using Access = History::Access;
        using Link = History::Link;
        using Op = History::Op;
        using Event = History::Event;

      public:
        bool open{};
        RenderGraphPanel graph;
        SyncInspector sync;
        LifetimePanel lifetimes;

        bool visible() const { return open || graph.open || sync.open || lifetimes.open; }

        ResourceEvents* begin()
        {
            _started = visible() && !_paused;
            return _started ? &_events : nullptr;
        }

        bool recording() const { return _started && visible() && !_paused; }

        void finish(VkDevice device, const ResourceCatalog& list, DrawTrace& trace, bool keepTrace)
        {
            Memory::Tracker::read(device, _memory);
            _history.push(keepTrace ? trace.frame() : trace.take(), _events, list.entries, _memory);
            _events.events.clear();
            _cursor = int(_history.size()) - 1;
        }

        void select(std::string name)
        {
            _name = std::move(name);
            _filter.Clear();
            _access = 0;
            _focus = open = true;
            _selected = 0;
            _target = SyncAnalysis::none;
            _logged = false;
        }

        void reset()
        {
            _visible.clear();
            graph.reset();
            sync.reset();
            lifetimes.reset();
            _target = SyncAnalysis::none;
            _history.clear();
            _events = {};
            _memory = {};
            _paused = _logged = _started = false;
            _cursor = 0;
        }

        // All views share the same cursor. A jump pins the selected frame.
        void draw(ResourceInspector& inspector, DrawInspector& draws)
        {
            if (!visible())
            {
                if (_history.size())
                    reset();
                return;
            }
            if (open)
                historyWindow(inspector, draws);
            if (graph.open)
            {
                graph.draw(_history, _cursor, draws, [&] { toolbar(); });
                if (!graph.viewHistory.empty())
                {
                    _paused = true;
                    select(std::exchange(graph.viewHistory, {}));
                }
            }
            if (lifetimes.open)
            {
                lifetimes.draw(_history, _cursor, _paused, graph, [&] { toolbar(); });
                if (!lifetimes.historyName.empty())
                    select(std::exchange(lifetimes.historyName, {}));
            }
            if (sync.open)
            {
                sync.draw(_history, _cursor, _paused, graph, [&] { toolbar(); });
                if (!sync.historyName.empty())
                {
                    select(std::exchange(sync.historyName, {}));
                    _target = std::exchange(sync.historyOrder, SyncAnalysis::none);
                }
            }
        }

      private:
        void historyWindow(ResourceInspector& inspector, DrawInspector& draws)
        {
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1180.f, size.x - 24), std::min(668.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            if (_focus)
                ImGui::SetNextWindowFocus();
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Resource History    [Ctrl+H]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!_history.size())
                    ImGui::TextDisabled("Waiting for a full frame...");
                else
                {
                    toolbar();
                    const auto& f = _history.at(_cursor);
                    if (_name.empty() && !f.items.empty())
                    {
                        const auto it = std::ranges::find_if(f.items, [](const auto& pair)
                        {
                            return pair.second.reads && pair.second.writes;
                        });
                        _name = (it != f.items.end() ? it : f.items.begin())->first;
                    }
                    resources(f);
                    ImGui::SameLine();
                    ImGui::BeginChild("Sequence");
                    if (const auto it = f.items.find(_name); it != f.items.end())
                        sequence(f, it->second, inspector, draws);
                    else
                        ImGui::TextWrapped("Resource unavailable in this frame. Select a resource from the list.");
                    ImGui::EndChild();
                    _focus = false;
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

        History _history;
        Memory::Snapshot _memory;
        ResourceEvents _events;
        std::string _name;
        ImGuiTextFilter _filter;
        int _cursor{}, _access{};
        bool _started{}, _paused{}, _focus{}, _logged{}, _global{};
        size_t _selected{}, _target = SyncAnalysis::none;
        std::vector<Link> _visible;

        static bool shortcut(ImGuiKey key)
        {
            return ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                   !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(key, false);
        }

        static const char* label(Access access)
        {
            constexpr const char* labels[] = {"Read", "Write", "Storage?", "Barrier", "Global", "R + W"};
            return labels[size_t(access)];
        }

        static ImVec4 color(Access access)
        {
            constexpr ImVec4 colors[] = {{.47f,.84f,1,1}, {1,.71f,.38f,1}, {.86f,.68f,1,1},
                                        {.46f,.92f,.72f,1}, {.69f,.73f,.79f,1}, {1,.86f,.55f,1}};
            return colors[size_t(access)];
        }

        static const char* operation(Op op)
        {
            constexpr const char* names[] = {"Image barrier", "Memory barrier", "Copy source", "Copy destination",
                "Buffer to image", "Update buffer", "Fill buffer", "Blit source", "Blit destination",
                "Load attachment", "Clear attachment", "Resolve target", "Buffer barrier"};
            return names[size_t(op)];
        }

        static const char* layout(VkImageLayout value)
        {
            switch (value)
            {
                case VK_IMAGE_LAYOUT_UNDEFINED: return "Undefined";
                case VK_IMAGE_LAYOUT_GENERAL: return "General";
                case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: return "Shader read";
                case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: return "Color";
                case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL: return "Depth/stencil";
                case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return "Transfer src";
                case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return "Transfer dst";
                default: return string_VkImageLayout(value);
            }
        }

        void toolbar()
        {
            if (ImGui::Button(_paused ? "Resume  Ctrl+End" : "Freeze  Ctrl+End") || shortcut(ImGuiKey_End))
            {
                _paused = !_paused;
                std::printf("GPU history %s frame=%llu\n", _paused ? "frozen" : "live", _history.at(_cursor).calls.number);
                std::fflush(stdout);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x * .35f, 315.f));
            if (ImGui::SliderInt("##Frame", &_cursor, 0, int(_history.size()) - 1, "Slot %d", ImGuiSliderFlags_AlwaysClamp))
                _paused = true;
            ImGui::SameLine();
            const auto& f = _history.at(_cursor);
            ImGui::Text("%s  #%llu    %zu frames    %zu resources    %zu commands",
                        _paused ? "FROZEN" : "LIVE", f.calls.number, _history.size(), f.items.size(), f.calls.rows.size());
            if (f.omitted)
                ImGui::TextColored(color(Access::Write), "Partial trace: %zu commands or events omitted", f.omitted);
            ImGui::Separator();
        }

        void resources(const Frame& f)
        {
            ImGui::BeginChild("Resources", {std::min(ImGui::GetContentRegionAvail().x * .28f, 310.f), 0});
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Filter", "Filter resources...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
            if (ImGui::BeginTable("Objects", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Resource");
                ImGui::TableSetupColumn("Events", ImGuiTableColumnFlags_WidthFixed, 48);
                ImGui::TableHeadersRow();
                for (const auto& [name, item] : f.items)
                {
                    if (!_filter.PassFilter(name.c_str()))
                        continue;
                    ImGui::TableNextColumn();
                    if (ImGui::Selectable(name.c_str(), _name == name, ImGuiSelectableFlags_SpanAllColumns))
                    {
                        _name = name;
                        _selected = 0;
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s\n%s   allocation #%llu", name.c_str(), item.image ? "Image" : "Buffer", item.allocation);
                    if (_focus && _name == name)
                        ImGui::SetScrollHereY();
                    ImGui::TableNextColumn();
                    ImGui::Text("%zu", item.links.size());
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();
        }

        void frameStrip()
        {
            // The same logical name may rotate between different allocations in consecutive frames.
            const auto start = ImGui::GetCursorScreenPos();
            const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
            const float step = width / float(_history.size());
            ImGui::InvisibleButton("##ResourceFrames", {width, 31});
            const int hover = ImGui::IsItemHovered() ? std::clamp(int((ImGui::GetMousePos().x - start.x) / step),
                                                                  0, int(_history.size()) - 1) : -1;
            auto* draw = ImGui::GetWindowDrawList();
            const History::Item* items[History::capacity]{};
            size_t peak = 1;
            for (size_t i = 0; i < _history.size(); ++i)
            {
                const auto& frame = _history.at(i);
                if (auto it = frame.items.find(_name); it != frame.items.end())
                {
                    items[i] = &it->second;
                    peak = std::max(peak, items[i]->reads + items[i]->writes + items[i]->storage + items[i]->barriers);
                }
            }
            for (int i = 0; i < int(_history.size()); ++i)
            {
                const float left = start.x + step * i;
                const float right = left + std::max(1.f, step - 1);
                float y = start.y + 29;
                draw->AddRectFilled({left, start.y}, {right, y}, IM_COL32(29, 38, 49, 255));
                const auto bar = [&](size_t count, Access access)
                {
                    if (!count)
                        return;
                    const float top = y - 27.f * float(count) / float(peak);
                    draw->AddRectFilled({left, top}, {right, y}, ImGui::GetColorU32(color(access)));
                    y = top;
                };
                if (const auto* item = items[i])
                {
                    bar(item->reads, Access::Read);
                    bar(item->writes, Access::Write);
                    bar(item->storage, Access::Storage);
                    bar(item->barriers, Access::Barrier);
                    if (i == hover)
                        ImGui::SetTooltip("Frame #%llu   allocation #%llu\nRead %zu   Write %zu   Storage? %zu   Barriers %zu",
                                          _history.at(i).calls.number, item->allocation, item->reads,
                                          item->writes, item->storage, item->barriers);
                }
                if (i == _cursor || i == hover)
                    draw->AddRect({left, start.y}, {right, start.y + 30}, IM_COL32_WHITE);
            }
            if (hover >= 0 && ImGui::IsItemClicked())
            {
                _cursor = hover;
                _paused = true;
            }
        }

        void sequence(const Frame& f, const History::Item& item, ResourceInspector& inspector, DrawInspector& draws)
        {
            if (!_logged)
            {
                std::printf("GPU history: %s frame=%llu allocation=%llu reads=%zu writes=%zu storage=%zu "
                            "barriers=%zu global=%zu omitted=%zu\n", _name.c_str(), f.calls.number, item.allocation,
                            item.reads, item.writes, item.storage, item.barriers, f.global.size(), f.omitted);
                std::fflush(stdout);
                _logged = true;
            }
            if (ImGui::Button("Graph"))
            {
                _paused = true;
                graph.select(_name);
            }
            ImGui::SameLine();
            if (ImGui::Button("Sync"))
            {
                _paused = true;
                sync.select(_name);
            }
            ImGui::SameLine();
            if (ImGui::Button("Lifetimes"))
            {
                _paused = true;
                lifetimes.select(_name);
            }
            ImGui::SameLine();
            ImGui::TextColored(color(Access::Read), "%s", _name.c_str());
            ImGui::SameLine();
            ImGui::Text("%s   allocation #%llu   %llu B", item.image ? "Image" : "Buffer", item.allocation, item.bytes);
            if (item.bindingBytes)
                ImGui::TextDisabled("%s binding in block [%llu, %llu)", item.image ? "Image" : "Buffer",
                                    item.bindingOffset, item.bindingOffset + item.bindingBytes);
            if (item.origin.line())
            {
                const std::string_view path = item.origin.file_name();
                ImGui::TextDisabled("Created at %s:%u", path.data() + (path.find_last_of("\\/") + 1), item.origin.line());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s:%u\n%s", path.data(), item.origin.line(), item.origin.function_name());
            }
            ImGui::TextColored(color(Access::Read), "Read %zu", item.reads);
            ImGui::SameLine();
            ImGui::TextColored(color(Access::Write), "Write %zu", item.writes);
            ImGui::SameLine();
            ImGui::TextColored(color(Access::Storage), "Storage? %zu", item.storage);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Storage descriptor with unspecified read/write direction");
            ImGui::SameLine();
            ImGui::TextColored(color(Access::Barrier), "Barriers %zu", item.barriers);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(116);
            if (ImGui::Combo("##Access", &_access, "All events\0Read\0Write\0Storage?\0Barrier\0"))
                _selected = 0;
            ImGui::SameLine();
            ImGui::Checkbox("Global", &_global);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Include frame-wide memory barriers for context. They do not name a resource.");

            frameStrip();
            _visible.clear();
            const auto append = [&](const Link& link)
            {
                if (!_access || _access == 1 + int(link.access) || (_access == 4 && link.access == Access::Global) ||
                    (link.access == Access::ReadWrite && (_access == 1 || _access == 2)))
                    _visible.push_back(link);
            };
            size_t next = 0;
            for (const auto& link : item.links)
            {
                while (_global && next < f.global.size() && f.global[next].order < link.order)
                    append(f.global[next++]);
                append(link);
            }
            while (_global && next < f.global.size())
                append(f.global[next++]);
            if (_target != SyncAnalysis::none)
            {
                auto where = std::ranges::find(_visible, _target, &Link::order);
                _selected = size_t(where - _visible.begin());
            }
            if (_selected >= _visible.size())
                _selected = 0;
            if (ImGui::BeginTable("Uses", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                                  {0, std::max(80.f, ImGui::GetContentRegionAvail().y - 162.f)}))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Access", ImGuiTableColumnFlags_WidthFixed, 64);
                ImGui::TableSetupColumn("Pass");
                ImGui::TableSetupColumn("Command");
                ImGui::TableSetupColumn("Binding / transition");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(int(_visible.size()));
                if (_target != SyncAnalysis::none && _selected < _visible.size())
                    clipper.IncludeItemByIndex(int(_selected));
                while (clipper.Step())
                    for (int j = clipper.DisplayStart; j < clipper.DisplayEnd; ++j)
                        row(f, j);
                _target = SyncAnalysis::none;
                ImGui::EndTable();
            }
            if (_visible.empty())
                ImGui::TextDisabled("No matching events recorded in this frame.");
            else
                details(f, item.image, _visible[_selected], inspector, draws);
        }

        void row(const Frame& f, int index)
        {
            const auto& link = _visible[index];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (_target == link.order)
                ImGui::SetScrollHereY();
            ImGui::PushID(index);
            ImGui::PushStyleColor(ImGuiCol_Text, color(link.access));
            if (ImGui::Selectable(label(link.access), _selected == size_t(index), ImGuiSelectableFlags_SpanAllColumns))
                _selected = index;
            ImGui::PopStyleColor();
            ImGui::PopID();
            ImGui::TableNextColumn();
            if (link.pass)
            {
                const auto& pass = f.calls.passes[link.pass - 1];
                ImGui::Text("%02zu  %s%s", link.pass, pass.name.empty() ? "Attachments" : pass.name.c_str(), pass.suffix.c_str());
            }
            else
                ImGui::TextDisabled("Outside pass");
            ImGui::TableNextColumn();
            if (link.binding)
            {
                ImGui::Text("#%zu  %s", link.index + 1, DrawTrace::name(f.calls.rows[link.index].command.kind));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(DrawInspector::role(*link.binding).c_str());
            }
            else
            {
                const auto& e = f.events[link.index];
                ImGui::TextUnformatted(operation(e.op));
                ImGui::TableNextColumn();
                if (e.op == Op::Barrier)
                    ImGui::Text("%s -> %s", layout(e.from), layout(e.to));
                else
                    ImGui::TextDisabled("After %zu commands", e.before);
            }
        }

        void details(const Frame& f, bool image, const Link& link, ResourceInspector& inspector, DrawInspector& draws)
        {
            const auto* r = link.binding;
            const Event event = r ? Event{} : f.events[link.index];
            const unsigned mip = r ? r->mip : event.mip, layer = r ? r->layer : event.layer;
            const auto offset = r ? r->offset : event.offset;
            ImGui::Separator();
            if (ImGui::Button("Inspect live resource  Ctrl+O") || shortcut(ImGuiKey_O))
                inspector.select({_name, int(mip), int(layer), size_t(offset)});
            if (link.access == Access::Barrier || link.access == Access::Global)
            {
                ImGui::SameLine();
                if (ImGui::Button("Inspect barrier"))
                {
                    _paused = true;
                    sync.select(link.access == Access::Global ? std::string{} : _name, link.order);
                }
            }
            if (link.pass)
            {
                ImGui::SameLine();
                if (ImGui::Button("Pass in graph"))
                {
                    _paused = true;
                    graph.select(_name, link.pass);
                }
            }
            if (r)
            {
                ImGui::SameLine();
                if (ImGui::Button("Inspect command  Ctrl+Enter") || shortcut(ImGuiKey_Enter))
                    draws.select(f.calls, link.index);
                const auto& row = f.calls.rows[link.index];
                ImGui::TextWrapped("#%zu  vkCmd%s    Pipeline #%llu    %s", link.index + 1,
                                   DrawTrace::name(row.command.kind), row.pipeline, row.shader.c_str());
            }
            else if (event.op == Op::Global)
                ImGui::TextDisabled("Frame-wide memory barrier. No specific resource named.");
            if (link.access != Access::Global)
            {
                if (image)
                    ImGui::Text("Mip %u  (%u levels)    Layer %u  (%u layers)", mip, r ? r->levels : event.levels,
                                layer, r ? r->layers : event.layers);
                else
                {
                    ImGui::Text("Offset %llu B", offset);
                    const auto bytes = r ? r->bytes : event.bytes;
                    if (bytes)
                    {
                        ImGui::SameLine();
                        if (bytes == VK_WHOLE_SIZE)
                            ImGui::TextUnformatted("To end");
                        else
                            ImGui::Text("Length %llu B", bytes);
                    }
                }
            }
            if (link.access == Access::Barrier || link.access == Access::Global)
            {
                ImGui::TextWrapped("From  %s  /  %s", string_VkPipelineStageFlags2(event.srcStage).c_str(),
                                   string_VkAccessFlags2(event.srcAccess).c_str());
                ImGui::TextWrapped("To    %s  /  %s", string_VkPipelineStageFlags2(event.dstStage).c_str(),
                                   string_VkAccessFlags2(event.dstAccess).c_str());
            }
        }
    };
} // namespace Eugenix::Vulkan
