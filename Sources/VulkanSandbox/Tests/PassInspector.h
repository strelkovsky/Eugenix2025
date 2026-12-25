#pragma once

#include <set>
#include <unordered_map>
#include "Render/Vulkan/GpuTimestamps.h"
#include "ResourceInspector.h"

namespace Eugenix::Vulkan
{
    // One trace per frame in flight. Query pairs are independent of the sample's own checkpoints.
    class PassInspector
    {
      public:
        enum class Access { Storage, Input, Target };
        static constexpr size_t limit = 256;
        bool open{};

        bool recording() const { return _frame != nullptr; }
        bool active() const { return _pass != nullptr; }

        Result<> start(VkPhysicalDevice gpu, VkDevice device, uint32_t family, uint32_t count,
                       VkCommandBuffer cmd, unsigned slot)
        {
            if (!open || _paused)
                return {};
            if (_slots.empty())
            {
                EX_TRY(_queries.initialize(gpu, device, family, count, 2 * limit));
                _slots.resize(count);
            }
            _slot = slot;
            _frame = &_slots[slot];
            _frame->rows.clear();
            _frame->truncated = false;
            _frame->number = ++_serial;
            _queries.begin(cmd, slot);
            return {};
        }

        void begin(VkCommandBuffer cmd, unsigned draws, std::string_view name = {},
                   VkExtent3D groups = {})
        {
            if (!_frame)
                return;
            if (_frame->rows.size() == limit || !_queries.checkpoint(cmd, _slot))
            {
                _frame->truncated = true;
                return;
            }
            _pass = &_frame->rows.emplace_back();
            _pass->name = name;
            _pass->groups = groups;
            _pass->draws = draws;
            _bindings.emplace_back();
        }

        void shader(const std::string& stage)
        {
            if (!_pass || stage.empty())
                return;
            if (_pass->name.empty())
                _pass->name = stage;
            if (std::ranges::find(_pass->shaders, stage) == _pass->shaders.end())
                _pass->shaders.push_back(stage);
        }

        void image(const Texture* texture, Access access, unsigned mip = 0, unsigned layer = 0)
        {
            if (!_pass || !texture)
                return;
            if (mip == VK_REMAINING_MIP_LEVELS)
                mip = 0;
            if (access == Access::Target && (texture->levels > 1 || texture->layers == 6))
            {
                if (texture->levels > 1)
                    _pass->suffix = std::format("   mip {}", mip);
                if (texture->layers == 6 && !_pass->groups.width)
                    _pass->suffix += std::format("   face {}", layer);
            }
            _bindings.back().insert({access, texture->handle(), {}, mip, layer});
        }

        void buffer(VkBuffer handle, Access access = Access::Input)
        {
            if (_pass && handle)
                _bindings.back().insert({access, {}, handle});
        }

        void backbuffer()
        {
            if (_pass)
                _pass->screen = true;
        }

        void end(VkCommandBuffer cmd, unsigned draws)
        {
            if (!_pass)
                return;
            if (!_queries.checkpoint(cmd, _slot))
                _frame->truncated = true;
            _pass->draws = draws - _pass->draws;
            if (_pass->name.empty())
                _pass->name = "Clear / attachments";
            _pass = nullptr;
        }

        // Resolve handles before frameStorage rotates its buffers. Published rows contain only values.
        void finish(VkCommandBuffer cmd, const ResourceCatalog& list)
        {
            _queries.end(cmd, _slot);
            std::unordered_map<VkImage, const std::string*> images;
            std::unordered_map<VkBuffer, const std::string*> buffers;
            for (const auto& entry : list.entries)
            {
                if (entry.image)
                    images.emplace(entry.image->handle(), &entry.name);
                else
                    buffers.emplace(entry.buffer->handle(), &entry.name);
            }
            for (size_t i = 0; i < _bindings.size(); ++i)
            {
                auto& row = _frame->rows[i];
                for (auto& ref : _bindings[i])
                {
                    const auto* name = ref.image ? images[ref.image] : buffers[ref.buffer];
                    if (name)
                        row.links.push_back({ref.access, {*name, int(ref.mip), int(ref.layer)}});
                    else
                        ++row.unknown;
                }
                std::ranges::sort(row.links, [](const Link& a, const Link& b)
                {
                    return a.access != b.access ? a.access > b.access : a.resource.name < b.resource.name;
                });
            }
            _bindings.clear();
            _frame = nullptr;
        }

        Result<> complete(VkDevice device, unsigned slot)
        {
            if (_slots.empty() || !_slots[slot].number)
                return {};
            auto& frame = _slots[slot];
            if (open && !_paused)
            {
                GpuTiming timing;
                EX_ASSIGN(timing, _queries.read(device, slot));
                // Intervals 0, 2, 4... are gaps outside the measured rendering and dispatch commands.
                if (timing.intervals.size() == frame.rows.size() * 2 + 1)
                    for (size_t i = 0; i < frame.rows.size(); ++i)
                        frame.rows[i].ms = timing.intervals[2 * i + 1];
                if (!_display.number)
                    report(frame);
                std::swap(_display, frame);
            }
            frame.number = 0;
            return {};
        }

        // Called only during presentation teardown, after the queue is idle.
        void detach(VkDevice device)
        {
            _queries.shutdown(device);
            _slots.clear();
            _bindings.clear();
            _frame = nullptr;
            _pass = nullptr;
            _display = {};
            _paused = false;
        }

        void draw(ResourceInspector& inspector)
        {
            if (!open)
            {
                _display.number = 0;
                _paused = false;
                return;
            }

            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(950.f, size.x - 24), std::min(610.f, size.y - 24)},
                                     ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Pass Inspector    [Ctrl+F4]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!_display.number || _display.rows.empty())
                    ImGui::TextDisabled("Waiting for a completed frame...");
                else
                    showFrame(inspector);
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        struct Binding
        {
            Access access;
            VkImage image{};
            VkBuffer buffer{};
            unsigned mip{}, layer{};
            auto operator<=>(const Binding&) const = default;
        };
        struct Link
        {
            Access access;
            ResourceInspector::Selection resource;
        };
        struct Row
        {
            std::string name, suffix;
            VkExtent3D groups{};
            unsigned draws{}, unknown{};
            bool screen{};
            std::optional<double> ms;
            std::vector<std::string> shaders;
            std::vector<Link> links;
        };
        struct Trace
        {
            uint64_t number{};
            bool truncated{};
            std::vector<Row> rows;
        };

        GpuTimestamps _queries;
        unsigned _slot{};
        uint64_t _serial{};
        std::vector<Trace> _slots;
        std::vector<std::set<Binding>> _bindings;
        Trace* _frame{};
        Row* _pass{};
        Trace _display;
        size_t _selected{};
        bool _paused{};
        ImGuiTextFilter _filter;

        static const char* role(Access access)
        {
            switch (access)
            {
                case Access::Target: return "Outputs";
                case Access::Input: return "Inputs";
                default: return "Storage bindings";
            }
        }

        static void report(const Trace& frame)
        {
            std::printf("GPU passes: %zu%s\n", frame.rows.size(), frame.truncated ? " (truncated)" : "");
            for (const auto& row : frame.rows)
            {
                std::printf("  %s %s | %.6f ms | %u draws | %zu links\n",
                            row.groups.width ? "Compute" : "Graphics", row.name.c_str(),
                            row.ms.value_or(-1), row.draws, row.links.size());
            }
            std::fflush(stdout);
        }

        void showFrame(ResourceInspector& inspector)
        {
            const auto& rows = _display.rows;
            double total{}, peak{};
            for (auto& row : rows)
            {
                total += row.ms.value_or(0);
                peak = std::max(peak, row.ms.value_or(0));
            }
            ImGui::Checkbox("Freeze", &_paused);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Keep this trace and stop recording. Resource previews remain live.");
            ImGui::SameLine();
            ImGui::Text("Trace #%llu    %zu passes", _display.number, rows.size());
            ImGui::SameLine();
            if (rows.front().ms)
                ImGui::TextColored({.52f, .86f, 1, 1}, "Measured  %.3f ms", total);
            else
                ImGui::TextDisabled("GPU timing unavailable");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Filter", "Filter passes...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
            if (_display.truncated)
                ImGui::TextColored({1, .7f, .3f, 1}, "Showing the first %zu passes", limit);

            _selected = std::min(_selected, rows.size() - 1);
            ImGui::BeginChild("Sequence", {ImGui::GetContentRegionAvail().x * .60f, 0}, ImGuiChildFlags_Borders);
            if (ImGui::BeginTable("Passes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 32);
                ImGui::TableSetupColumn("Pass");
                ImGui::TableSetupColumn("GPU ms", ImGuiTableColumnFlags_WidthFixed, 62);
                ImGui::TableSetupColumn("vs peak", ImGuiTableColumnFlags_WidthFixed, 83);
                ImGui::TableHeadersRow();
                for (size_t i = 0; i < rows.size(); ++i)
                {
                    auto& row = rows[i];
                    if (!_filter.PassFilter(row.name.c_str()))
                        continue;
                    ImGui::PushID(int(i));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    const auto color = row.groups.width ? ImVec4(.98f, .72f, .35f, 1) : ImVec4(.44f, .83f, 1, 1);
                    ImGui::TextColored(color, "%02zu", i + 1);
                    ImGui::TableNextColumn();
                    const auto label = row.name + row.suffix;
                    if (ImGui::Selectable(label.c_str(), _selected == i, ImGuiSelectableFlags_SpanAllColumns))
                        _selected = i;
                    ImGui::TableNextColumn();
                    if (row.ms)
                        ImGui::Text("%.4f", *row.ms);
                    else
                        ImGui::TextDisabled("--");
                    ImGui::TableNextColumn();
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
                    ImGui::ProgressBar(peak > 0 ? float(row.ms.value_or(0) / peak) : 0,
                                       {-1, ImGui::GetTextLineHeight()}, "");
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("Details");
            auto& row = rows[_selected];
            ImGui::TextColored({.52f, .86f, 1, 1}, "PASS %02zu", _selected + 1);
            ImGui::TextWrapped("%s%s", row.name.c_str(), row.suffix.c_str());
            if (row.groups.width)
                ImGui::Text("Compute   %u x %u x %u groups", row.groups.width, row.groups.height, row.groups.depth);
            else
                ImGui::Text("Graphics   Draw calls (sample)  %u", row.draws);
            if (row.ms && total > 0)
                ImGui::Text("%.4f ms    %.1f%% of measured time", *row.ms, 100 * *row.ms / total);
            for (auto& stage : row.shaders)
                if (stage != row.name)
                    ImGui::TextDisabled("%s", stage.c_str());
            if (!row.links.empty())
            {
                ImGui::TextDisabled("Click a resource for live end-of-frame data");
                ImGui::TextDisabled("Ctrl+Enter opens the first resource");
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                    !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Enter, false))
                    inspector.select(row.links.front().resource);
            }
            for (auto access : {Access::Target, Access::Input, Access::Storage})
            {
                bool header = access == Access::Target && row.screen;
                if (header)
                {
                    ImGui::SeparatorText(role(access));
                    ImGui::TextDisabled("Swapchain");
                }
                int index = 0;
                ImGui::PushID(int(access));
                for (auto& link : row.links)
                {
                    if (link.access != access)
                        continue;
                    if (!header)
                        ImGui::SeparatorText(role(access));
                    header = true;
                    auto& resource = link.resource;
                    std::string label = resource.name;
                    if (resource.mip || resource.layer)
                        label += std::format("   mip {} / layer {}", resource.mip, resource.layer);
                    ImGui::PushID(index++);
                    if (ImGui::Selectable(label.c_str()))
                        inspector.select(resource);
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            if (row.unknown)
                ImGui::TextDisabled("%u uncatalogued bindings", row.unknown);
            ImGui::EndChild();
        }
    };
} // namespace Eugenix::Vulkan
