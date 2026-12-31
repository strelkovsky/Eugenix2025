#pragma once

#include <deque>
#include <optional>
#include <unordered_map>
#include "ResourceInspector.h"

namespace Eugenix::Vulkan
{
    class MemoryInspector
    {
      public:
        bool open{};

        void draw(VkDevice device, VkPhysicalDevice gpu, const VkPhysicalDeviceMemoryProperties& properties,
                  bool hasBudget, const ResourceCatalog& list, ResourceInspector& inspector, const FrameSubmission& submission)
        {
            Memory::Tracker::read(device, _snapshot);
            const auto& totals = _snapshot.totals;
            if (hasBudget && (!_budget || ImGui::GetTime() >= _refresh))
            {
                _budget = DeviceLocalMemory::estimates(gpu);
                _refresh = ImGui::GetTime() + .25;
            }
            const auto local = DeviceLocalMemory::collect(properties, _budget ? &*_budget : nullptr);
            if (_history.size() == historySize)
                _history.pop_front();
            _history.push_back({totals.live.bytes, totals.local.bytes});
            if (!_used || (_history.size() == historySize && !_full))
            {
                _used = true;
                _full = _history.size() == historySize;
                log("sample");
            }

            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1060.f, size.x - 24), std::min(706.f, size.y - 24)},
                                     ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Memory Inspector    [Ctrl+M]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                overview(local);
                const auto& lifetime = submission.lifetime();
                const auto& progress = lifetime.stats();
                ImGui::Text("Graphics queue   submitted %llu   completed %llu   in flight %llu",
                            progress.submitted, progress.completed, progress.submitted - progress.completed);
                ImGui::Text("Deferred destruction   %zu pending   %llu peak   %llu released",
                            lifetime.pending(), progress.peakPending, progress.released);
                const auto& uploads = submission.uploadStats();
                ImGui::Text("Uploads   %llu requests   %.2f MiB   %llu allocations   %llu page reuses   %.2f MiB cached",
                            uploads.requests, double(uploads.bytes) / 1048576.0, uploads.allocations, uploads.reused,
                            double(uploads.cachedBytes) / 1048576.0);
                baseline();
                if (ImGui::BeginTabBar("MemoryTabs"))
                {
                    if (ImGui::BeginTabItem("Allocations"))
                    {
                        ImGui::BeginChild("Breakdown", {std::min(320.f, ImGui::GetContentRegionAvail().x * .35f), 0},
                                          ImGuiChildFlags_Borders);
                        categories();
                        ImGui::EndChild();
                        ImGui::SameLine();
                        ImGui::BeginChild("Live");
                        allocations(list, inspector);
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Memory heaps"))
                    {
                        heaps(properties);
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

        void shutdown(VkDevice device)
        {
            const auto final = Memory::Tracker::detach(device);
            if (_used || final.live.count)
                std::printf("GPU memory shutdown: created=%llu freed=%llu live=%u bytes=%llu\n",
                            final.created, final.released, final.live.count, final.live.bytes);
        }

      private:
        static constexpr size_t historySize = 120;
        static constexpr const char* names[] = {"Color images", "Depth images", "Buffers", "Transfers",
                                                 "Acceleration", "Micromaps", "Descriptor heaps"};
        static_assert(std::size(names) == Memory::kinds);
        static constexpr auto blue = IM_COL32(92, 192, 248, 255);
        static constexpr auto green = IM_COL32(110, 233, 182, 255);
        static constexpr auto orange = IM_COL32(254, 184, 98, 255);

        struct Sample
        {
            VkDeviceSize total{}, local{};
        };

        Memory::Snapshot _snapshot;
        std::optional<Memory::Totals> _mark;
        std::optional<VkPhysicalDeviceMemoryBudgetPropertiesEXT> _budget;
        std::deque<Sample> _history;
        double _refresh{};
        size_t _category = Memory::kinds;
        ImGuiTextFilter _filter;
        bool _localOnly{}, _newOnly{}, _used{}, _full{};

        static double mib(VkDeviceSize bytes) { return double(bytes) / 1048576.; }

        void log(const char* event) const
        {
            const auto& t = _snapshot.totals;
            std::printf("GPU memory %s: count=%u bytes=%llu local=%llu peak=%llu images=%u buffers=%u "
                        "AS=%llu budget=%s history=%zu\n", event, t.live.count, t.live.bytes, t.local.bytes,
                        t.peak, t.groups[size_t(Memory::Kind::Image)].count + t.groups[size_t(Memory::Kind::Depth)].count,
                        t.groups[size_t(Memory::Kind::Buffer)].count, t.groups[size_t(Memory::Kind::Acceleration)].bytes,
                        _budget ? "on" : "off", _history.size());
            std::fflush(stdout);
        }

        void overview(const DeviceLocalMemory& local)
        {
            const auto& t = _snapshot.totals;
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(blue), "TRACKED   %.2f MiB", mib(t.live.bytes));
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(green), "   LOCAL   %.2f MiB", mib(t.local.bytes));
            ImGui::SameLine();
            ImGui::Text("   Peak %.2f MiB    Local peak %.2f MiB    %u live    %zu / %zu frames",
                        mib(t.peak), mib(t.localPeak), t.live.count, _history.size(), historySize);

            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
            constexpr float height = 87;
            ImGui::InvisibleButton("##MemoryHistory", {width, height});
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(origin, {origin.x + width, origin.y + height}, IM_COL32(19, 28, 38, 255));
            VkDeviceSize maxBytes = 1;
            for (auto& sample : _history)
                maxBytes = std::max(maxBytes, sample.total);
            const float step = width / _history.size();
            const auto y = [&](VkDeviceSize value)
            {
                return origin.y + height - 2 - float(double(value) / maxBytes) * (height - 10);
            };
            for (size_t i = 0; i < _history.size(); ++i)
            {
                const auto& sample = _history[i];
                const float x = origin.x + i * step;
                const float right = x + std::max(1.f, step - 1);
                const float top = y(sample.total);
                draw->AddRectFilled({x, top}, {right, origin.y + height - 1}, IM_COL32(54, 118, 166, 255));
                draw->AddRectFilled({x, y(sample.local)}, {right, origin.y + height - 1}, IM_COL32(56, 149, 129, 255));
                draw->AddLine({x, top}, {right, top}, blue);
            }
            if (_mark && _mark->live.bytes <= maxBytes)
            {
                const float line = y(_mark->live.bytes);
                draw->AddLine({origin.x, line}, {origin.x + width, line}, orange);
            }
            if (ImGui::IsItemHovered())
            {
                const size_t i = size_t(std::clamp((ImGui::GetMousePos().x - origin.x) / step,
                                                   0.f, float(_history.size() - 1)));
                const auto& sample = _history[i];
                ImGui::SetTooltip("%zu samples ago\nTracked %.3f MiB\nDevice-local %.3f MiB\nOther heaps %.3f MiB",
                                  _history.size() - 1 - i, mib(sample.total), mib(sample.local),
                                  mib(sample.total - sample.local));
            }

            if (_budget && local.budget)
            {
                const float ratio = float(double(local.usage) / local.budget);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImGui::ColorConvertU32ToFloat4(ratio >= .9f ? orange : blue));
                ImGui::ProgressBar(std::min(ratio, 1.f), {155, 0}, "");
                ImGui::PopStyleColor();
                ImGui::SameLine();
                ImGui::Text("Driver estimate   %.1f / %.1f MiB local budget   (%.1f%%)    Capacity %.0f MiB",
                            mib(local.usage), mib(local.budget), ratio * 100, mib(local.capacity));
            }
            else
                ImGui::TextDisabled("Local capacity %.0f MiB   /   Driver budget unavailable", mib(local.capacity));
        }

        void baseline()
        {
            const auto& t = _snapshot.totals;
            const bool shortcut = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                                  ImGui::GetIO().KeyCtrl && !ImGui::GetIO().WantTextInput &&
                                  ImGui::IsKeyPressed(ImGuiKey_B, false);
            if (ImGui::Button("Set baseline  Ctrl+B") || shortcut)
            {
                if (_mark)
                {
                    const auto retained = _snapshot.retainedSince(_mark->created);
                    std::printf("GPU memory comparison: new=%u bytes=%llu freed=%llu\n",
                                retained.count, retained.bytes, t.released - _mark->released);
                }
                _mark = t;
                log("baseline");
            }
            ImGui::SameLine();
            if (_mark)
            {
                if (ImGui::Button("Clear"))
                {
                    _mark.reset();
                    _newOnly = false;
                    return;
                }
                const auto retained = _snapshot.retainedSince(_mark->created);
                ImGui::SameLine();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(orange),
                                   "Net %+.3f MiB   New still live %u (%.3f MiB)   Freed %llu",
                                   mib(t.live.bytes) - mib(_mark->live.bytes), retained.count,
                                   mib(retained.bytes), t.released - _mark->released);
                ImGui::TextDisabled("Compare after repeating the same workload. New allocations may be cached or in flight.");
            }
            else
                ImGui::TextDisabled("Mark a stable frame, repeat an action, then filter for new allocations.");
        }

        void categories()
        {
            const auto& t = _snapshot.totals;
            ImGui::SeparatorText("Tracked allocations");
            if (ImGui::Selectable("All categories", _category == Memory::kinds))
                _category = Memory::kinds;
            for (size_t i = 0; i < Memory::kinds; ++i)
            {
                const auto& group = t.groups[i];
                ImGui::PushID(int(i));
                if (ImGui::Selectable(names[i], _category == i))
                    _category = i;
                ImGui::SameLine(148);
                ImGui::Text("%4u  %8.2f MiB", group.count, mib(group.bytes));
                const auto change = _mark ? mib(group.bytes) - mib(_mark->groups[i].bytes) : 0.;
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImGui::ColorConvertU32ToFloat4(blue));
                ImGui::ProgressBar(t.live.bytes ? float(double(group.bytes) / t.live.bytes) : 0,
                                   {_mark ? 155.f : -1.f, 6}, "");
                ImGui::PopStyleColor();
                if (_mark)
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%+.3f MiB", change);
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            ImGui::Text("Created %llu   Freed %llu", t.created, t.released);
            ImGui::TextWrapped("Dedicated Buffer and Texture memory, including alignment and temporary resources.");
        }

        void heaps(const VkPhysicalDeviceMemoryProperties& properties) const
        {
            ImGui::TextWrapped("Driver estimates include allocations outside the tracked wrappers. "
                               "Host-visible memory can also reside in a local heap.");
            if (!ImGui::BeginTable("Heaps", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
                return;
            for (const char* title : {"Heap", "Capacity MiB", "Tracked MiB", "Allocations", "Driver MiB", "Budget MiB"})
                ImGui::TableSetupColumn(title);
            ImGui::TableHeadersRow();
            for (uint32_t i = 0; i < properties.memoryHeapCount; ++i)
            {
                const auto& heap = properties.memoryHeaps[i];
                const auto& tracked = _snapshot.totals.heaps[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%u  %s", i, heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? "Local" : "Other");
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", mib(heap.size));
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", mib(tracked.bytes));
                ImGui::TableNextColumn();
                ImGui::Text("%u", tracked.count);
                ImGui::TableNextColumn();
                if (_budget)
                    ImGui::Text("%.2f", mib(_budget->heapUsage[i]));
                else
                    ImGui::TextDisabled("--");
                ImGui::TableNextColumn();
                if (_budget)
                    ImGui::Text("%.2f", mib(_budget->heapBudget[i]));
                else
                    ImGui::TextDisabled("--");
            }
            ImGui::EndTable();
        }

        void allocations(const ResourceCatalog& list, ResourceInspector& inspector)
        {
            ImGui::SetNextItemWidth(std::max(100.f, ImGui::GetContentRegionAvail().x - 250));
            if (ImGui::InputTextWithHint("##Name", "Filter resources...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                _filter.Build();
            ImGui::SameLine();
            ImGui::Checkbox("Local only", &_localOnly);
            ImGui::SameLine();
            ImGui::BeginDisabled(!_mark);
            ImGui::Checkbox("New only", &_newOnly);
            ImGui::EndDisabled();
            ImGui::TextDisabled("Largest first   /   Click a named resource to inspect its contents");

            std::unordered_map<VkBuffer, const std::string*> buffers;
            std::unordered_map<VkImage, const std::string*> images;
            for (const auto& entry : list.entries)
            {
                if (entry.image)
                    images.emplace(entry.image->handle(), &entry.name);
                else
                    buffers.emplace(entry.buffer->handle(), &entry.name);
            }

            if (!ImGui::BeginTable("Live allocations", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                                         ImGuiTableFlags_Resizable))
                return;
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 52);
            ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthFixed, 118);
            ImGui::TableSetupColumn("Heap", ImGuiTableColumnFlags_WidthFixed, 48);
            ImGui::TableSetupColumn("MiB", ImGuiTableColumnFlags_WidthFixed, 82);
            ImGui::TableHeadersRow();

            const auto lookup = [](const auto& map, auto handle) -> const std::string*
            {
                const auto it = map.find(handle);
                return it == map.end() ? nullptr : it->second;
            };
            std::vector<std::pair<const Memory::Allocation*, const std::string*>> rows;
            rows.reserve(_snapshot.allocations.size());
            for (const auto& a : _snapshot.allocations)
            {
                const auto kind = size_t(a.resource.kind);
                const bool recent = _mark && a.id > _mark->created;
                if ((_category != Memory::kinds && _category != kind) || (_localOnly && !a.local) ||
                    (_newOnly && !recent))
                    continue;

                const auto* name = a.resource.image ? lookup(images, a.resource.image) : lookup(buffers, a.resource.buffer);
                for (const auto& binding : a.resource.images)
                    if (auto* image = lookup(images, binding.image); image && _filter.PassFilter(image->c_str()))
                    {
                        name = image;
                        break;
                    }
                if (!_filter.PassFilter(name ? name->c_str() : names[kind]))
                {
                    name = nullptr;
                    for (const auto& binding : a.resource.bindings)
                        if (auto* alias = lookup(buffers, binding.buffer); alias && _filter.PassFilter(alias->c_str()))
                        {
                            name = alias;
                            break;
                        }
                    if (!name)
                        continue;
                }
                rows.emplace_back(&a, name);
            }

            ImGuiListClipper clipper;
            clipper.Begin(int(rows.size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    allocationRow(*rows[i].first, rows[i].second, inspector, buffers, images);
            }
            ImGui::EndTable();
        }

        void allocationRow(const Memory::Allocation& a, const std::string* name, ResourceInspector& inspector,
                           const std::unordered_map<VkBuffer, const std::string*>& buffers,
                           const std::unordered_map<VkImage, const std::string*>& images) const
        {
            const auto kind = size_t(a.resource.kind);
            const bool recent = _mark && a.id > _mark->created;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (recent)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(orange), "+%llu", a.id);
            else
                ImGui::Text("%llu", a.id);
            ImGui::TableNextColumn();
            if (name)
            {
                if (ImGui::Selectable(name->c_str()))
                    inspector.select({*name});
            }
            else
                ImGui::TextDisabled("%s", names[kind]);
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::Text("%s   #%llu", name ? name->c_str() : names[kind], a.id);
                ImGui::Text("%llu bytes   /   memory type %u", a.bytes, a.type);
                for (const auto& binding : a.resource.bindings)
                {
                    const auto it = buffers.find(binding.buffer);
                    ImGui::Text("%s   [%llu, %llu)", it == buffers.end() ? "Buffer" : it->second->c_str(),
                                binding.offset, binding.offset + binding.bytes);
                }
                for (const auto& binding : a.resource.images)
                {
                    const auto it = images.find(binding.image);
                    ImGui::Text("%s   [%llu, %llu)", it == images.end() ? "Cached image" : it->second->c_str(),
                                binding.offset, binding.offset + binding.bytes);
                }
                if (a.resource.alias)
                    ImGui::TextUnformatted("Transient image pair / shared allocation");
                const auto size = a.resource.extent;
                if (!a.resource.images.empty())
                    ImGui::Text("%zu image bindings", a.resource.images.size());
                else if (a.resource.image)
                    ImGui::Text("Extent %u x %u x %u", size.width, size.height, size.depth);
                else
                    ImGui::Text("Buffer usage 0x%08x", a.resource.usage);
                ImGui::EndTooltip();
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(names[kind]);
            ImGui::TableNextColumn();
            ImGui::Text("%u %s", a.heap, a.local ? "L" : "");
            ImGui::TableNextColumn();
            if (a.bytes < 1024)
                ImGui::TextUnformatted("<0.001");
            else
                ImGui::Text("%.3f", mib(a.bytes));
        }
    };
} // namespace Eugenix::Vulkan
