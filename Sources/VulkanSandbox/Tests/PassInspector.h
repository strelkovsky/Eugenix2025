#pragma once

#include <set>
#include <unordered_map>
#include "Render/Vulkan/GpuTimestamps.h"
#include "ResourceInspector.h"
#include "GpuTimeline.h"
#include "DrawTrace.h"

namespace Eugenix::Vulkan
{
    // One trace per frame in flight. Query pairs are independent of the sample's own checkpoints.
    class PassInspector
    {
      public:
        using Access = DrawTrace::Access;
        DrawTrace calls;
        static constexpr size_t limit = 256;
        bool open{};

        bool recording() const { return _frame != nullptr || calls.recording(); }
        bool active() const { return _pass != nullptr || calls.active(); }

        Status start(const VulkanDeviceInfo& vk, uint32_t count,
                       VkCommandBuffer cmd, unsigned slot, uint64_t number)
        {
            if (!open || _history.paused())
                return {};
            if (_slots.empty())
            {
                EX_TRY(_queries.initialize(vk, count, 2 * limit));
                _slots.resize(count);
            }
            if (slot >= _slots.size())
                return fail(ErrorKind::InvalidState, "Invalid pass inspector slot");
            EX_TRY(_queries.begin(cmd, slot));
            _slot = slot;
            _frame = &_slots[slot].emplace();
            _frame->number = number;
            return {};
        }

        void begin(VkCommandBuffer cmd, unsigned draws, std::string_view name = {},
                   VkExtent3D groups = {})
        {
            calls.begin(name);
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

        // For compute dispatches and legacy passes the entire recording fits in one call.
        // Read the draw counter again after recording, even when the callback fails.
        Status record(VkCommandBuffer cmd, const uint32_t& draws, std::string_view name, auto&& commands,
                      VkExtent3D groups = {})
        {
            begin(cmd, draws, name, groups);
            auto result = commands();
            end(cmd, draws);
            return result;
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

        void image(const Texture* texture, Access access, unsigned mip = 0, unsigned layer = 0,
                   int binding = -1, bool resolve = false, uint32_t element = 0)
        {
            if (!texture)
                return;
            const auto levels = mip == VK_REMAINING_MIP_LEVELS ? texture->levels : 1u;
            const bool depth = texture->format == depthFormat || texture->format == VK_FORMAT_D32_SFLOAT;
            const auto layers = binding >= 0 || depth ? texture->layers : 1u;
            if (mip == VK_REMAINING_MIP_LEVELS)
                mip = 0;
            if (access == Access::Target || binding >= 0)
                calls.image(texture->handle(), access, mip, layer, binding, levels, layers, resolve, depth, element);
            if (access == Access::Target && (texture->levels > 1 || texture->layers == 6))
            {
                std::string suffix;
                if (texture->levels > 1)
                    suffix = std::format("   mip {}", mip);
                if (texture->layers == 6 && binding < 0)
                    suffix += std::format("   face {}", layer);
                if (_pass)
                    _pass->suffix = suffix;
                calls.suffix(std::move(suffix));
            }
            if (_pass)
                _bindings.back().insert({access, texture->handle(), {}, mip, layer});
        }

        void buffer(VkBuffer handle, Access access = Access::Input, int binding = -1, VkDeviceSize offset = 0,
                    VkDeviceSize bytes = 0)
        {
            if (binding >= 0)
                calls.buffer(handle, access, uint32_t(binding), offset, bytes);
            if (_pass && handle)
                _bindings.back().insert({access, {}, handle});
        }

        void backbuffer(bool load = false)
        {
            calls.screen(load);
            if (_pass)
                _pass->screen = true;
        }

        void end(VkCommandBuffer cmd, unsigned draws)
        {
            calls.end();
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
        Status finish(VkCommandBuffer cmd, const ResourceCatalog& list)
        {
            if (_frame)
                EX_TRY(_queries.end(cmd, _slot));
            std::unordered_map<VkImage, const std::string*> images;
            std::unordered_map<VkBuffer, const std::string*> buffers;
            for (const auto& entry : list.entries)
            {
                if (entry.image)
                    images.emplace(entry.image->handle(), &entry.name);
                else
                    buffers.emplace(entry.buffer->handle(), &entry.name);
            }
            if (calls.recording())
                calls.finish(images, buffers);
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
            return {};
        }

        Status complete(unsigned slot, std::optional<double> gpuMs, double cpuMs)
        {
            if (slot >= _slots.size() || !_slots[slot])
                return {};
            if (open && !_history.paused())
            {
                auto& frame = *_slots[slot];
                frame.gpuMs = gpuMs;
                frame.cpuMs = cpuMs;
                GpuTiming timing;
                EX_ASSIGN(timing, _queries.read(slot));
                // Even intervals are gaps. Keep internal gaps, excluding the lead-in and tail.
                if (timing.intervals.size() == frame.rows.size() * 2 + 1)
                {
                    for (size_t i = 0; i < frame.rows.size(); ++i)
                    {
                        if (i)
                            frame.spanMs += timing.intervals[2 * i];
                        frame.rows[i].startMs = frame.spanMs;
                        frame.rows[i].ms = timing.intervals[2 * i + 1];
                        frame.spanMs += *frame.rows[i].ms;
                    }
                }
                if (_history.frames().empty())
                    report(frame);
                const bool filling = _history.frames().size() + 1 == _history.capacity;
                _history.push(std::move(frame));
                if (filling)
                {
                    std::printf("GPU timeline ready: %zu frames\n", _history.capacity);
                    std::fflush(stdout);
                }
            }
            _slots[slot].reset();
            return {};
        }

        // Called only during presentation teardown, after the queue is idle.
        void detach()
        {
            _queries.shutdown();
            _slots.clear();
            _bindings.clear();
            _frame = nullptr;
            _pass = nullptr;
            _history.clear();
        }

        void draw(ResourceInspector& inspector)
        {
            if (!open)
            {
                if (!_history.frames().empty())
                    _history.clear();
                return;
            }

            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1100.f, size.x - 24), std::min(742.f, size.y - 24)},
                                     ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Timeline & Pass Inspector    [Ctrl+F4]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (_history.frames().empty())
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
            double startMs{};
            std::vector<std::string> shaders;
            std::vector<Link> links;
        };
        struct Trace
        {
            uint64_t number{};
            std::optional<double> gpuMs;
            double cpuMs{}, spanMs{};
            bool truncated{};
            std::vector<Row> rows;
        };

        GpuTimestamps _queries;
        unsigned _slot{};
        std::vector<std::optional<Trace>> _slots;
        std::vector<std::set<Binding>> _bindings;
        Trace* _frame{};
        Row* _pass{};
        Timeline::History<Trace> _history;
        size_t _selected{};
        ImGuiTextFilter _filter;

        static const char* role(Access access)
        {
            switch (access)
            {
                case Access::ReadWrite: return "Read/write buffers";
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
            Timeline::controls(_history);
            const auto& frame = _history.selected();
            const auto& rows = frame.rows;
            if (rows.empty())
            {
                ImGui::TextDisabled("No recorded passes");
                return;
            }
            const auto* ref = _history.reference();
            const auto diff = ref ? Timeline::compare(rows, ref->rows) : Timeline::Comparison{};
            const bool partial = frame.truncated || (ref && ref->truncated);
            const auto before = [&](size_t i) -> const Row*
            {
                return ref && diff.matches[i] ? &ref->rows[*diff.matches[i]] : nullptr;
            };
            double total{}, peak{}, increase{};
            size_t largest{};
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const auto ms = rows[i].ms.value_or(0);
                total += ms;
                peak = std::max(peak, ms);
                const auto* old = before(i);
                if (old && old->ms && ms - *old->ms > increase)
                {
                    increase = ms - *old->ms;
                    largest = i;
                }
            }
            _selected = std::min(_selected, rows.size() - 1);
            const auto previous = _selected;
            Timeline::passes(frame, _selected);
            ImGui::Text("%zu passes", rows.size());
            ImGui::SameLine();
            if (rows.front().ms)
                ImGui::TextColored({.52f, .86f, 1, 1}, "Measured  %.3f ms", total);
            else
                ImGui::TextDisabled("GPU timing unavailable");
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Timeline::graphics), "Graphics");
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Timeline::compute), "Compute");
            ImGui::SameLine();
            ImGui::BeginDisabled(increase <= 0);
            if (ImGui::Button("Largest increase"))
            {
                _selected = largest;
                _history.select(_history.index());
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Freeze and select the largest increase among matched passes");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##Filter", "Filter passes...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
            if (partial)
                ImGui::TextColored({1, .7f, .3f, 1}, "Incomplete comparison: trace limited to %zu passes", limit);

            const bool jump = previous != _selected;
            if (jump)
                _filter.Clear();
            ImGui::BeginChild("Sequence", {ImGui::GetContentRegionAvail().x * .64f, 0}, ImGuiChildFlags_Borders);
            if (ImGui::BeginTable("Passes", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 32);
                ImGui::TableSetupColumn("Pass");
                ImGui::TableSetupColumn("GPU ms", ImGuiTableColumnFlags_WidthFixed, 62);
                ImGui::TableSetupColumn("Delta ms", ImGuiTableColumnFlags_WidthFixed, 75);
                ImGui::TableSetupColumn("vs peak", ImGuiTableColumnFlags_WidthFixed, 72);
                ImGui::TableHeadersRow();
                for (size_t i = 0; i < rows.size(); ++i)
                {
                    auto& row = rows[i];
                    if (!_filter.PassFilter(row.name.c_str()))
                        continue;
                    ImGui::PushID(int(i));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    const auto color = ImGui::ColorConvertU32ToFloat4(row.groups.width ? Timeline::compute :
                                                                                        Timeline::graphics);
                    ImGui::TextColored(color, "%02zu", i + 1);
                    ImGui::TableNextColumn();
                    const auto label = row.name + row.suffix;
                    if (ImGui::Selectable(label.c_str(), _selected == i, ImGuiSelectableFlags_SpanAllColumns))
                        _selected = i;
                    if (jump && _selected == i)
                        ImGui::SetScrollHereY();
                    ImGui::TableNextColumn();
                    if (row.ms)
                        ImGui::Text("%.4f", *row.ms);
                    else
                        ImGui::TextDisabled("--");
                    ImGui::TableNextColumn();
                    const auto* old = before(i);
                    if (old && old->ms && row.ms)
                        Timeline::delta(*row.ms - *old->ms);
                    else
                        ImGui::TextDisabled("%s", ref && !old && !partial ? "New" : "--");
                    ImGui::TableNextColumn();
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
                    ImGui::ProgressBar(peak > 0 ? float(row.ms.value_or(0) / peak) : 0,
                                       {-1, ImGui::GetTextLineHeight()}, "");
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                }
                if (!partial)
                    for (const auto i : diff.removed)
                    {
                        const auto& row = ref->rows[i];
                        if (!_filter.PassFilter(row.name.c_str()))
                            continue;
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("--");
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("%s%s", row.name.c_str(), row.suffix.c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("--");
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("Removed");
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
            if (const auto* old = before(_selected); old && old->ms && row.ms)
                ImGui::Text("Reference %.4f ms    %+.4f ms", *old->ms, *row.ms - *old->ms);
            if (row.ms)
                ImGui::TextDisabled("Interval %.4f - %.4f ms", row.startMs, row.startMs + *row.ms);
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
            for (auto access : {Access::Target, Access::ReadWrite, Access::Input, Access::Storage})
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
