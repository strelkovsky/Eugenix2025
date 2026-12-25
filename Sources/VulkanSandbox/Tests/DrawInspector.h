#pragma once

#include <cstdio>
#include <format>
#include "DrawTrace.h"
#include "PipelineInspector.h"
#include "BufferViewer.h"

namespace Eugenix::Vulkan
{
    class DrawInspector
    {
        using Kind = DrawTrace::Kind;
        using Role = DrawTrace::Role;
        using Row = DrawTrace::Row;
        using Frame = DrawTrace::Frame;
        using Resource = DrawTrace::Resource;

      public:
        bool open{};

        void select(const Frame& frame, size_t index)
        {
            _held = frame;
            _selected = index;
            _filter.Clear();
            _kind = 0;
            open = _ready = _frozen = _focus = true;
            std::printf("GPU draws selected: frame=%llu command=%zu\n", frame.number, index + 1);
            std::fflush(stdout);
        }

        void draw(DrawTrace& trace, uint64_t number, const Pipelines::Catalog& catalog,
                  PipelineInspector& pipelines, ResourceInspector& resources, BufferView::Viewer& viewer)
        {
            if (!open)
            {
                if (_ready)
                    reset(trace);
                return;
            }
            if (_focus)
                ImGui::SetNextWindowFocus();
            const auto& frame = _frozen ? _held : trace.frame();
            if (_ready && !_logged)
            {
                report(frame);
                _logged = true;
            }
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1180.f, size.x - 24), std::min(704.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Draw Call Inspector    [Ctrl+J]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!_ready)
                    ImGui::TextDisabled("Waiting for a submitted frame...");
                else
                {
                    toolbar(frame);
                    sequence(frame);
                    _focus = false;
                    ImGui::SameLine();
                    ImGui::BeginChild("Command", {}, ImGuiChildFlags_Borders);
                    if (_selected < frame.rows.size())
                        details(frame, catalog, pipelines, resources, viewer);
                    else
                        ImGui::TextDisabled(frame.rows.empty() ? "No draw or dispatch commands" : "No matching commands");
                    ImGui::EndChild();
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
            if (open && !_frozen)
            {
                _held = {};
                trace.start(number);
                _ready = true;
            }
        }

        void reset(DrawTrace& trace)
        {
            trace = {};
            _held = {};
            _ready = _logged = _frozen = _focus = false;
            _selected = 0;
            _visible.clear();
        }

      private:
        Frame _held;
        bool _ready{}, _logged{}, _frozen{}, _focus{};
        size_t _selected{};
        int _kind{};
        ImGuiTextFilter _filter;
        std::vector<size_t> _visible;

        static ImVec4 color(Kind kind)
        {
            return kind == Kind::Dispatch ? ImVec4(.44f, .92f, .71f, 1.f) :
                   kind == Kind::Draw || kind == Kind::Indexed ? ImVec4(.36f, .77f, 1.f, 1.f) :
                                                                 ImVec4(1.f, .75f, .38f, 1.f);
        }

        static bool shortcut(ImGuiKey key)
        {
            return ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                   !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(key, false);
        }

        static void report(const Frame& f)
        {
            std::printf("GPU draws: frame=%llu passes=%zu commands=%zu dispatches=%zu indirect=%zu omitted=%zu\n",
                        f.number, f.passes.size(), f.rows.size(), f.dispatches, f.indirect, f.omitted);
            for (size_t i = 0; i < std::min<size_t>(f.rows.size(), 12); ++i)
            {
                const auto& row = f.rows[i];
                const auto& c = row.command;
                std::printf("  Command #%zu pass=%zu %s pipeline=%llu shader=%s count=%u instances=%u "
                            "groups=%ux%ux%u resources=%zu targets=%zu\n", i + 1, row.pass + 1,
                            DrawTrace::name(c.kind), row.pipeline, row.shader.c_str(), c.count, c.instances,
                            c.groups.width, c.groups.height, c.groups.depth, row.resources.size(),
                            f.passes[row.pass].targets.size());
            }
            std::fflush(stdout);
        }

        void toolbar(const Frame& f)
        {
            if (ImGui::Button(_frozen ? "Resume  Ctrl+End" : "Freeze  Ctrl+End") || shortcut(ImGuiKey_End))
            {
                _frozen = !_frozen;
                if (_frozen)
                    _held = f;
                std::printf("GPU draws %s frame=%llu\n", _frozen ? "frozen" : "live", f.number);
                std::fflush(stdout);
            }
            ImGui::SameLine();
            ImGui::Text("%s  #%llu    %zu passes", _frozen ? "FROZEN" : "LIVE", f.number, f.passes.size());
            ImGui::SameLine();
            ImGui::TextColored(color(Kind::Draw), "   Direct %zu", f.rows.size() - f.indirect - f.dispatches);
            ImGui::SameLine();
            ImGui::TextColored(color(Kind::Indirect), "   Indirect %zu", f.indirect);
            ImGui::SameLine();
            ImGui::TextColored(color(Kind::Dispatch), "   Dispatch %zu", f.dispatches);
            if (f.omitted)
                ImGui::TextColored(color(Kind::Indirect), "Trace limited to %zu commands. %zu omitted.", DrawTrace::limit, f.omitted);
            ImGui::SetNextItemWidth(143);
            ImGui::Combo("##Kind", &_kind, "All commands\0Direct\0Indirect\0Dispatch\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Filter", "Filter by pass, command or shader...", _filter.InputBuf,
                                         sizeof(_filter.InputBuf)))
                _filter.Build();
        }

        void sequence(const Frame& f)
        {
            _visible.clear();
            for (size_t i = 0; i < f.rows.size(); ++i)
            {
                const auto& row = f.rows[i];
                const auto& c = row.command;
                const int kind = c.kind == Kind::Dispatch ? 3 : c.indirect() ? 2 : 1;
                if (_kind && kind != _kind)
                    continue;
                if (_filter.IsActive() && !_filter.PassFilter(f.passes[row.pass].name.c_str()) &&
                    !_filter.PassFilter(row.shader.c_str()) && !_filter.PassFilter(DrawTrace::name(c.kind)))
                    continue;
                _visible.push_back(i);
            }
            if (!std::ranges::contains(_visible, _selected))
                _selected = _visible.empty() ? f.rows.size() : _visible.front();

            ImGui::BeginChild("Sequence", {ImGui::GetContentRegionAvail().x * .56f, 0}, ImGuiChildFlags_Borders);
            if (ImGui::BeginTable("Draws", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36);
                ImGui::TableSetupColumn("Pass");
                ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthFixed, 184);
                ImGui::TableSetupColumn("Pipeline", ImGuiTableColumnFlags_WidthFixed, 58);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(int(_visible.size()));
                if (_focus && _selected < _visible.size())
                    clipper.IncludeItemByIndex(int(_selected));
                while (clipper.Step())
                    for (int j = clipper.DisplayStart; j < clipper.DisplayEnd; ++j)
                    {
                        const auto i = _visible[j];
                        const auto& row = f.rows[i];
                        const auto& pass = f.passes[row.pass];
                        ImGui::PushID(int(i));
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::Text("%zu", i + 1);
                        if (_focus && _selected == i)
                            ImGui::SetScrollHereY();
                        ImGui::TableNextColumn();
                        if (ImGui::Selectable("##row", _selected == i, ImGuiSelectableFlags_SpanAllColumns))
                            _selected = i;
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s%s\n%s", pass.name.c_str(), pass.suffix.c_str(), row.shader.c_str());
                        ImGui::SameLine(0, 0);
                        ImGui::Text("%02zu  %s%s", row.pass + 1, pass.name.c_str(), pass.suffix.c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextColored(color(row.command.kind), "%s", DrawTrace::name(row.command.kind));
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", row.pipeline);
                        ImGui::PopID();
                    }
                ImGui::EndTable();
            }
            ImGui::EndChild();
        }

        static void parameters(const Row& row)
        {
            const auto& c = row.command;
            if (c.kind == Kind::Dispatch)
                ImGui::Text("Workgroups   %u x %u x %u", c.groups.width, c.groups.height, c.groups.depth);
            else if (c.indirect())
            {
                ImGui::Text("%s %u    Stride %u bytes", c.kind == Kind::Count ? "Max draws" : "Draw count", c.count, c.stride);
                ImGui::Text("Argument offset %llu bytes", c.offset);
                if (c.kind == Kind::Count)
                    ImGui::Text("Counter offset %llu bytes", c.countOffset);
                ImGui::TextWrapped("Indirect arguments are read by the GPU. Individual draws are not expanded.");
            }
            else
            {
                ImGui::Text("%s %u    First %u", c.indexed() ? "Indices" : "Vertices", c.count, c.first);
                ImGui::Text("Instances %u    First instance %u", c.instances, c.firstInstance);
                if (c.indexed())
                    ImGui::Text("Vertex offset %d", c.base);
            }
            if (c.indexed())
                ImGui::Text("Index type %s", string_VkIndexType(row.indexType));
        }

      public:
        static std::string role(const Resource& r)
        {
            switch (r.role)
            {
                case Role::Attachment: return "Target";
                case Role::Vertex: return std::format("Vertex {}", r.slot);
                case Role::Index: return "Index";
                case Role::Arguments: return "Arguments";
                case Role::Counter: return "Count buffer";
                case Role::Descriptor:
                    if (r.slot == 13)
                        return std::format("13[{}] Input", r.element);
                    return std::format("{} {}", r.slot, r.access == DrawTrace::Access::Target ? "Output" :
                                                       r.access == DrawTrace::Access::ReadWrite ? "Read/write" :
                                                       r.access == DrawTrace::Access::Storage ? "Storage" : "Input");
            }
            return {};
        }

      private:
        void details(const Frame& f, const Pipelines::Catalog& catalog, PipelineInspector& pipelines,
                     ResourceInspector& resources, BufferView::Viewer& viewer) const
        {
            const auto& row = f.rows[_selected];
            const auto& pass = f.passes[row.pass];
            ImGui::TextColored(color(row.command.kind), "#%zu    vkCmd%s", _selected + 1, DrawTrace::name(row.command.kind));
            ImGui::TextWrapped("Pass %zu    %s%s", row.pass + 1, pass.name.c_str(), pass.suffix.c_str());
            ImGui::SeparatorText("Arguments");
            parameters(row);

            ImGui::SeparatorText("Pipeline");
            ImGui::TextWrapped("#%llu   %s", row.pipeline, row.shader.c_str());
            if (std::ranges::any_of(catalog.live(), [&](const auto& entry) { return entry.second.id == row.pipeline; }))
            {
                if (ImGui::Button("Inspect pipeline  Ctrl+Enter") || shortcut(ImGuiKey_Enter))
                    pipelines.select(row.pipeline);
                if (row.command.indirect() || std::ranges::contains(row.resources, Role::Vertex, &DrawTrace::Resource::role))
                {
                    if (ImGui::Button("Buffer viewer / mesh  Ctrl+G") || shortcut(ImGuiKey_G))
                        viewer.select(&row);
                }
            }
            else
                ImGui::TextDisabled("Pipeline retired");

            ImGui::SeparatorText("Resources");
            ImGui::TextWrapped("Click for live end-of-frame data. Ctrl+O opens the first available resource.");
            bool first = true;
            int id = 0;
            const auto link = [&](const Resource& r)
            {
                ImGui::PushID(id++);
                ImGui::TextDisabled("%s", role(r).c_str());
                ImGui::SameLine(120);
                if (r.name.empty())
                    ImGui::TextDisabled("Uncatalogued");
                else
                {
                    std::string label = r.name;
                    if (r.mip || r.layer)
                        label += std::format("   mip {} / layer {}", r.mip, r.layer);
                    if (r.offset)
                        label += std::format("   +{} B", r.offset);
                    if (r.bytes && r.bytes != VK_WHOLE_SIZE)
                        label += std::format("   {} B", r.bytes);
                    if (ImGui::Selectable(label.c_str()) || (first && shortcut(ImGuiKey_O)))
                        resources.select({r.name, int(r.mip), int(r.layer), size_t(r.offset)});
                    first = false;
                }
                ImGui::PopID();
            };
            if (pass.screen)
                ImGui::TextDisabled("Swapchain");
            for (const auto& r : pass.targets)
                link(r);
            // Prefer a compute output over its uniforms when following the shortcut.
            for (bool output : {true, false})
                for (const auto& r : row.resources)
                    if ((r.access == DrawTrace::Access::ReadWrite || r.access == DrawTrace::Access::Target) == output)
                        link(r);
        }
    };
} // namespace Eugenix::Vulkan
