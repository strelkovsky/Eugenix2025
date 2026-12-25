#pragma once

#include "RenderGraphPanel.h"
#include "SyncAnalysis.h"

namespace Eugenix::Vulkan
{
    class SyncInspector
    {
        using Audit = SyncAnalysis;
        using Verdict = Audit::Verdict;
        using Hazard = Audit::Hazard;
        using Frame = ResourceHistory::Frame;
        using Link = ResourceHistory::Link;
        using Event = ResourceEvents::Event;
        using Op = ResourceEvents::Op;
        static constexpr ImVec4 blue{.43f, .8f, 1, 1}, green{.45f, .92f, .72f, 1};
        static constexpr ImVec4 amber{1, .74f, .4f, 1}, coral{1, .53f, .45f, 1};

      public:
        bool open{};
        std::string historyName;
        size_t historyOrder = Audit::none;

        void select(std::string name = {}, size_t order = Audit::none, bool pairs = false)
        {
            _resource = std::move(name);
            _order = order;
            _filter.Clear();
            _mode = 0;
            _pairs = pairs;
            _selected = _frame = Audit::none;
            _focus = open = true;
        }

        void reset()
        {
            _audit = {};
            _frame = _selected = _order = Audit::none;
            _visible.clear();
        }

        void draw(const ResourceHistory& history, int& cursor, bool& paused, RenderGraphPanel& graph, auto toolbar)
        {
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1340.f, size.x - 24), std::min(782.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            if (_focus)
                ImGui::SetNextWindowFocus();
            _focus = false;
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.052f, .075f, .105f, 1));
            if (ImGui::Begin("GPU Synchronization Inspector    [Ctrl+Y]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!history.size())
                    ImGui::TextDisabled("Waiting for a full frame...");
                else
                {
                    toolbar();
                    const auto& f = history.at(cursor);
                    if (f.calls.number != _frame)
                        update(f);
                    summary(f);
                    controls();
                    table(f);
                    if (_selected != Audit::none)
                    {
                        ImGui::Separator();
                        if (_pairs)
                            dependency(f, graph, paused);
                        else
                            barrier(f, graph, paused);
                    }
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        Audit _audit;
        ImGuiTextFilter _filter;
        std::string _resource;
        std::vector<size_t> _visible;
        size_t _selected = Audit::none, _order = Audit::none;
        uint64_t _frame = Audit::none;
        int _mode{};
        bool _focus{}, _pairs{}, _scroll{};

        static bool key(ImGuiKey code)
        {
            return ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                   !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(code, false);
        }

        static const char* hazard(Hazard type)
        {
            constexpr const char* labels[] = {"RAW", "WAR", "WAW"};
            return labels[size_t(type)];
        }

        static const char* verdict(Verdict result)
        {
            constexpr const char* labels[] = {"Direct", "Gap", "Scope?", "Chain?", "Linked"};
            return labels[size_t(result)];
        }

        static std::string compact(std::string flags, std::string_view prefix)
        {
            for (size_t pos = 0; (pos = flags.find(prefix, pos)) != std::string::npos;)
                flags.erase(pos, prefix.size());
            for (size_t pos = 0; (pos = flags.find("_BIT", pos)) != std::string::npos;)
                flags.erase(pos, 4);
            return flags;
        }

        static std::string stage(VkPipelineStageFlags2 bits)
        {
            if (bits == Audit::graphicsShaders)
                return "Graphics shader (stage unknown)";
            return bits ? compact(string_VkPipelineStageFlags2(bits), "VK_PIPELINE_STAGE_2_") : "NONE";
        }

        static std::string access(VkAccessFlags2 bits)
        {
            return bits ? compact(string_VkAccessFlags2(bits), "VK_ACCESS_2_") : "NONE";
        }

        static std::string pass(const Frame& f, size_t number)
        {
            if (!number)
                return "Transfer";
            const auto& p = f.calls.passes[number - 1];
            return std::format("#{:02}  {}{}", number, p.name.empty() ? "Attachments" : p.name, p.suffix);
        }

        static std::string location(const Frame& f, const Event& e)
        {
            if (e.pass)
                return pass(f, e.pass);
            return e.afterPass ? std::format("After #{}", e.afterPass) : "Before passes";
        }

        static std::string transition(const Event& e)
        {
            if (e.op == Op::Global)
                return "Global memory";
            if (e.op == Op::BufferBarrier)
                return e.bytes == VK_WHOLE_SIZE ? std::format("Buffer +{} to end", e.offset) :
                                                 std::format("Buffer +{} ({} B)", e.offset, e.bytes);
            const auto layout = [](VkImageLayout value)
            {
                std::string s = string_VkImageLayout(value);
                if (s.starts_with("VK_IMAGE_LAYOUT_"))
                    s.erase(0, 16);
                if (s.ends_with("_OPTIMAL"))
                    s.resize(s.size() - 8);
                return s;
            };
            return layout(e.from) + " -> " + layout(e.to);
        }

        void update(const Frame& f)
        {
            const bool initial = _frame == Audit::none;
            _frame = f.calls.number;
            _audit.build(f);
            if (initial && !_resource.empty() &&
                std::ranges::none_of(_audit.barriers, [&](const auto& b) { return b.name == _resource; }))
                _pairs = true;

            // Separate startup uploads from a representative frame for barrier A/B checks.
            if (initial || _frame == 8)
            {
                size_t partialBuffers = 0, mipBarriers = 0, mipReads = 0, faceBarriers = 0;
                for (const auto& barrier : _audit.barriers)
                {
                    const auto& e = f.events[barrier.event];
                    if (e.op == Op::BufferBarrier && (e.offset || e.bytes != VK_WHOLE_SIZE))
                        ++partialBuffers;
                    if (e.op == Op::Barrier && e.from == VK_IMAGE_LAYOUT_GENERAL &&
                        e.to == VK_IMAGE_LAYOUT_GENERAL && e.levels == 1 && e.layers == 1)
                    {
                        ++mipBarriers;
                        // A storage update such as checkerboard fill is also GENERAL -> GENERAL.
                        // A scoped pyramid dependency only exposes a sampled view to compute.
                        if (e.srcAccess == VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT &&
                            e.dstAccess == VK_ACCESS_2_SHADER_SAMPLED_READ_BIT &&
                            e.dstStage == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT)
                            ++mipReads;
                    }
                    if (e.op == Op::Barrier && e.to == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
                        e.layer > 0 && e.layers == 1 && e.levels == 1)
                        ++faceBarriers;
                }
                std::printf("%s frame=%llu images=%zu global=%zu wide=%zu repeated=%zu pairs=%zu "
                            "review=%zu unknown=%zu omitted=%zu limited=%d linked=%zu "
                            "calls2=%u batches=%u saved=%u largest=%u buffers=%zu "
                            "partialBuffers=%zu singleMip=%zu nonzeroLayers=%zu mipReads=%zu\n",
                            initial ? "GPU sync:" : "GPU sync steady:", _frame, _audit.images,
                            _audit.globals, _audit.broad, _audit.repeated, _audit.dependencies.size(),
                            _audit.review, _audit.unknown, f.omitted, int(_audit.limited), _audit.linked,
                            f.barriers.calls, f.barriers.batches, f.barriers.saved, f.barriers.largest, _audit.buffers,
                            partialBuffers, mipBarriers, faceBarriers, mipReads);
                for (size_t i = 0; initial && i < std::min<size_t>(_audit.dependencies.size(), 12); ++i)
                {
                    const auto& d = _audit.dependencies[i];
                    const auto& links = f.items.find(d.name)->second.links;
                    std::printf("  Sync pair %s %s %zu -> %zu %s uses=%zu\n", hazard(d.hazard), d.name.c_str(),
                                links[d.producer].pass, links[d.consumer].pass, verdict(d.result), d.uses);
                }
                size_t shown = 0;
                for (const auto& d : _audit.dependencies)
                {
                    if (shown == std::min<size_t>(_audit.review, 8))
                        break;
                    if (d.result == Verdict::Direct || d.result == Verdict::Linked)
                        continue;
                    const auto& links = f.items.find(d.name)->second.links;
                    std::printf("  Sync review %s %s %s -> %s %s candidates=%zu\n", hazard(d.hazard), d.name.c_str(),
                                pass(f, links[d.producer].pass).c_str(), pass(f, links[d.consumer].pass).c_str(),
                                verdict(d.result), d.candidates);
                    ++shown;
                }
                std::fflush(stdout);
            }
            if (_order != Audit::none)
            {
                for (size_t i = 0; i < _audit.barriers.size(); ++i)
                    if (_audit.barriers[i].order == _order)
                        _selected = i;
                _order = Audit::none;
                _scroll = true;
            }
        }

        void summary(const Frame& f) const
        {
            const auto stat = [](const char* label, size_t count, ImVec4 tint, const char* hint)
            {
                ImGui::TableNextColumn();
                ImGui::TextColored(tint, "%zu  %s", count, label);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", hint);
            };
            if (ImGui::BeginTable("Summary", 8, ImGuiTableFlags_BordersInnerV))
            {
                stat("Image", _audit.images, blue, "Explicit image barriers including swapchain transitions");
                stat("Buffer", _audit.buffers, blue, "Explicit buffer memory barriers");
                stat("Global", _audit.globals, blue, "Global memory barriers in the recorded command stream");
                stat("Wide", _audit.broad, amber, "ALL_COMMANDS or ALL_GRAPHICS in either stage mask");
                stat("Generic", _audit.generic, amber, "MEMORY_READ or MEMORY_WRITE in either access mask");
                stat("Repeat", _audit.repeated, amber, "Adjacent identical barriers without a layout change");
                stat("Linked", _audit.linked, blue, "Chains of image transitions with matching intermediate scopes");
                stat("Review", _audit.review, _audit.review ? coral : green, "Access pairs without a direct or linked scope match");
                ImGui::EndTable();
            }
            if (f.barriers.calls)
            {
                ImGui::TextColored(blue, "vkCmdPipelineBarrier2   %u calls    |    %u batches    |    %u calls saved    |    Largest batch %u",
                                   f.barriers.calls, f.barriers.batches, f.barriers.saved, f.barriers.largest);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Recorded synchronization2 calls before resource filtering. Savings vs. one call per barrier.");
            }
            if (f.omitted || _audit.limited)
                ImGui::TextColored(coral, "%s", f.omitted ? "Incomplete trace. Access pair analysis skipped." :
                                   "Analysis budget reached. Access pair list is partial.");
            ImGui::TextDisabled("Single-frame estimates   |   %zu unknown storage accesses   |   Review hints, not validation errors",
                                _audit.unknown);
        }

        void switchView(bool pairs, size_t index = Audit::none)
        {
            _pairs = pairs;
            _mode = 0;
            _selected = index;
            _scroll = true;
        }

        void controls()
        {
            if (ImGui::RadioButton(std::format("Barriers ({})", _audit.barriers.size()).c_str(), !_pairs))
                switchView(false);
            ImGui::SameLine();
            if (ImGui::RadioButton(std::format("Access pairs ({})", _audit.dependencies.size()).c_str(), _pairs))
                switchView(true);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(148);
            ImGui::Combo("##Kind", &_mode, _pairs ? "All pairs\0Review only\0RAW\0WAR\0WAW\0Direct\0Linked\0" :
                         "All barriers\0Wide stages\0Generic access\0Repeat candidates\0Images\0Global memory\0Batched images\0Buffers\0");
            ImGui::SameLine();
            if (!_resource.empty())
            {
                if (ImGui::Button(std::format("{}  x", _resource).c_str()))
                    _resource.clear();
                ImGui::SameLine();
            }
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Search", "Find resource or pass...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
        }

        void gather(const Frame& f)
        {
            _visible.clear();
            const auto matches = [&](const std::string& value) { return _filter.PassFilter(value.c_str()); };
            if (_pairs)
            {
                for (size_t i = 0; i < _audit.dependencies.size(); ++i)
                {
                    const auto& d = _audit.dependencies[i];
                    if ((!_resource.empty() && _resource != d.name) ||
                        (_mode == 1 && (d.result == Verdict::Direct || d.result == Verdict::Linked)) ||
                        (_mode == 5 && d.result != Verdict::Direct) || (_mode == 6 && d.result != Verdict::Linked) ||
                        (_mode >= 2 && _mode <= 4 && _mode - 2 != int(d.hazard)))
                        continue;
                    const auto& links = f.items.find(d.name)->second.links;
                    if (!_filter.IsActive() || matches(d.name) || matches(pass(f, links[d.producer].pass)) ||
                        matches(pass(f, links[d.consumer].pass)))
                        _visible.push_back(i);
                }
            }
            else
                for (size_t i = 0; i < _audit.barriers.size(); ++i)
                {
                    const auto& b = _audit.barriers[i];
                    const auto& e = f.events[b.event];
                    if ((!_resource.empty() && _resource != b.name) || (_mode == 1 && !b.broad) ||
                        (_mode == 2 && !b.generic) || (_mode == 3 && !b.repeated) ||
                        (_mode == 4 && e.op != Op::Barrier) || (_mode == 5 && e.op != Op::Global) ||
                        (_mode == 6 && (e.op != Op::Barrier || e.batchSize < 2)) ||
                        (_mode == 7 && e.op != Op::BufferBarrier))
                        continue;
                    if (!_filter.IsActive() || matches(b.name) || matches(location(f, e)) || matches(transition(e)))
                        _visible.push_back(i);
                }
        }

        void table(const Frame& f)
        {
            gather(f);
            auto it = std::ranges::find(_visible, _selected);
            if (it == _visible.end())
            {
                _selected = _visible.empty() ? Audit::none : _visible.front();
                it = _visible.begin();
            }
            if (_visible.empty())
            {
                ImGui::TextDisabled("No matching events recorded in this frame.");
                return;
            }
            const auto height = std::max(95.f, ImGui::GetContentRegionAvail().y - 230);
            if (ImGui::BeginTable(_pairs ? "Pairs" : "Barriers", _pairs ? 6 : 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_Resizable, {0, height}))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 39);
                if (!_pairs)
                    ImGui::TableSetupColumn("Call #", ImGuiTableColumnFlags_WidthFixed, 90);
                ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthStretch, 1.f);
                ImGui::TableSetupColumn(_pairs ? "Earlier access" : "Position", ImGuiTableColumnFlags_WidthStretch, 1.15f);
                ImGui::TableSetupColumn(_pairs ? "Later access" : "Transition", ImGuiTableColumnFlags_WidthStretch, 1.35f);
                ImGui::TableSetupColumn(_pairs ? "Type" : "Flags", ImGuiTableColumnFlags_WidthFixed, _pairs ? 44.f : 125.f);
                ImGui::TableSetupColumn(_pairs ? "Match" : "Direct", ImGuiTableColumnFlags_WidthFixed, 56);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(int(_visible.size()));
                if (_scroll)
                    clipper.IncludeItemByIndex(int(it - _visible.begin()));
                while (clipper.Step())
                    for (int j = clipper.DisplayStart; j < clipper.DisplayEnd; ++j)
                    {
                        const auto i = _visible[j];
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::PushID(int(i));
                        if (ImGui::Selectable(std::to_string(i + 1).c_str(), i == _selected, ImGuiSelectableFlags_SpanAllColumns))
                            _selected = i;
                        if (_scroll && i == _selected)
                            ImGui::SetScrollHereY();
                        ImGui::PopID();
                        if (_pairs)
                            pairRow(f, _audit.dependencies[i]);
                        else
                            barrierRow(f, _audit.barriers[i]);
                    }
                _scroll = false;
                ImGui::EndTable();
            }
        }

        static void column(const std::string& value)
        {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(value.c_str());
        }

        static void pairRow(const Frame& f, const Audit::Dependency& d)
        {
            const auto& links = f.items.find(d.name)->second.links;
            column(d.name);
            column(pass(f, links[d.producer].pass));
            column(pass(f, links[d.consumer].pass));
            column(hazard(d.hazard));
            ImGui::TableNextColumn();
            ImGui::TextColored(d.result == Verdict::Direct ? green : d.result == Verdict::Linked ? blue : coral, "%s", verdict(d.result));
        }

        static void barrierRow(const Frame& f, const Audit::Barrier& b)
        {
            const auto& e = f.events[b.event];
            ImGui::TableNextColumn();
            if (e.batchSize > 1)
                ImGui::TextColored(blue, "%u  [%u/%u]", e.call, e.batchIndex, e.batchSize);
            else if (e.call)
                ImGui::Text("%u", e.call);
            else
                ImGui::TextDisabled("Core");
            column(b.name);
            column(location(f, e));
            column(transition(e));
            ImGui::TableNextColumn();
            ImGui::TextColored(b.repeated ? coral : b.broad || b.generic ? amber : green, "%s",
                               b.repeated ? "Repeat" : b.broad && b.generic ? "Wide + generic" :
                               b.broad ? "Wide" : b.generic ? "Generic" : "-");
            ImGui::TableNextColumn();
            ImGui::Text("%zu", b.matches);
        }

        static void scopes(const char* from, const char* to, VkPipelineStageFlags2 src, VkPipelineStageFlags2 dst,
                           VkAccessFlags2 a, VkAccessFlags2 b)
        {
            if (ImGui::BeginTable("Scopes", 2, ImGuiTableFlags_BordersInnerV))
            {
                const auto show = [](const char* title, VkPipelineStageFlags2 stages, VkAccessFlags2 mask, ImVec4 tint)
                {
                    ImGui::TableNextColumn();
                    ImGui::TextColored(tint, "%s", title);
                    ImGui::TextWrapped("%s", stage(stages).c_str());
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s\n0x%016llX", string_VkPipelineStageFlags2(stages).c_str(), stages);
                    ImGui::TextWrapped("%s", access(mask).c_str());
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s\n0x%016llX", string_VkAccessFlags2(mask).c_str(), mask);
                };
                show(from, src, a, blue);
                show(to, dst, b, green);
                ImGui::EndTable();
            }
        }

        void navigation(const std::string& name, size_t order, size_t passNumber, RenderGraphPanel& graph, bool& paused)
        {
            if (ImGui::Button("Resource history  Ctrl+O") || key(ImGuiKey_O))
            {
                historyName = name;
                historyOrder = order;
                paused = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Graph  Ctrl+Enter") || key(ImGuiKey_Enter))
            {
                paused = true;
                graph.select(name, passNumber);
            }
        }

        void barrier(const Frame& f, RenderGraphPanel& graph, bool& paused)
        {
            const auto& b = _audit.barriers[_selected];
            const auto& e = f.events[b.event];
            ImGui::TextColored(blue, "#%zu   %s    %s", _selected + 1, b.name.c_str(), location(f, e).c_str());
            if (e.origin.line())
            {
                const std::string_view path = e.origin.file_name();
                ImGui::SameLine();
                ImGui::TextDisabled("   %s:%u", path.data() + (path.find_last_of("\\/") + 1), e.origin.line());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s:%u\n%s", path.data(), e.origin.line(), e.origin.function_name());
            }
            if (e.batchSize > 1)
                ImGui::TextColored(blue, "vkCmdPipelineBarrier2 #%u    Barrier %u of %u", e.call, e.batchIndex, e.batchSize);
            if (e.op == Op::Barrier)
                ImGui::TextWrapped("%s    Mip %u (%u)    Layer %u (%u)", transition(e).c_str(), e.mip, e.levels, e.layer, e.layers);
            else if (e.op == Op::BufferBarrier)
                ImGui::TextUnformatted(transition(e).c_str());
            else
                ImGui::TextDisabled("Global memory barrier    %zu preceding draw / dispatch commands", e.before);
            scopes("SOURCE", "DESTINATION", e.srcStage, e.dstStage, e.srcAccess, e.dstAccess);
            if (b.repeated)
                ImGui::TextColored(coral, "Identical adjacent masks and range. Check untraced work before merging.");
            else if (b.broad || b.generic)
                ImGui::TextColored(amber, "Broad scope. Review actual users, including previous and subsequent frames.");
            else
                ImGui::TextDisabled("A zero pair count does not establish that a barrier is redundant.");
            if (!e.swapchain && e.op != Op::Global)
            {
                navigation(b.name, b.order, e.pass, graph, paused);
                ImGui::SameLine();
            }
            if (b.matches && ImGui::Button("First matched pair"))
            {
                const auto it = std::ranges::find_if(_audit.dependencies, [&](const auto& d)
                {
                    return d.barrier == _selected && d.result == Verdict::Direct;
                });
                _filter.Clear();
                _resource.clear();
                switchView(true, size_t(it - _audit.dependencies.begin()));
                paused = true;
            }
        }

        void dependency(const Frame& f, RenderGraphPanel& graph, bool& paused)
        {
            const auto& d = _audit.dependencies[_selected];
            const auto& item = f.items.find(d.name)->second;
            const auto& a = item.links[d.producer];
            const auto& b = item.links[d.consumer];
            const auto src = Audit::scope(f, item, a), dst = Audit::scope(f, item, b);
            ImGui::TextColored(blue, "%s   %s    %s -> %s", hazard(d.hazard), d.name.c_str(),
                               pass(f, a.pass).c_str(), pass(f, b.pass).c_str());
            if (item.image)
                ImGui::Text("Mip %u (%u)    Layer %u (%llu)", unsigned(d.first >> 32), d.levels, unsigned(d.first), d.end - d.first);
            else if (d.end == UINT64_MAX)
                ImGui::Text("Offset %llu B    Length unknown", d.first);
            else
                ImGui::Text("Offset %llu B    Length %llu B", d.first, d.end - d.first);
            if (d.uses > 1)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("   %zu equivalent reads", d.uses);
            }
            scopes("EARLIER   /   inferred", "LATER   /   inferred", src.stages, dst.stages,
                   d.hazard == Hazard::WAR ? src.reads : src.writes, d.hazard == Hazard::RAW ? dst.reads : dst.writes);
            switch (d.result)
            {
                case Verdict::Direct:
                    ImGui::TextColored(green, d.hazard == Hazard::WAR ? "Direct stage match. WAR can use execution ordering alone." :
                                                                       "Direct stage and access match.");
                    break;
                case Verdict::Linked:
                    ImGui::TextColored(blue, "%zu image transitions with matching intermediate layouts and scopes.", d.candidates);
                    break;
                case Verdict::Gap:
                    ImGui::TextColored(coral, "No intervening explicit barrier recorded for this range.");
                    break;
                case Verdict::Scope:
                    ImGui::TextColored(amber, "No direct mask match. Check effective stages and access flags.");
                    break;
                case Verdict::Chain:
                    ImGui::TextColored(amber, "%zu candidates. Check dependency chains and implicit ordering.", d.candidates);
                    break;
            }
            navigation(d.name, b.order, b.pass, graph, paused);
            const auto jump = [&](const char* label, size_t index)
            {
                ImGui::SameLine();
                if (ImGui::Button(std::format("{} #{}", label, index + 1).c_str()))
                {
                    _filter.Clear();
                    _resource.clear();
                    switchView(false, index);
                    paused = true;
                }
            };
            if (d.result == Verdict::Linked)
                jump("First", d.firstBarrier);
            if (d.barrier != Audit::none)
                jump(d.result == Verdict::Linked ? "Last" : d.result == Verdict::Direct ? "Barrier" : "Candidate", d.barrier);
        }
    };
} // namespace Eugenix::Vulkan
