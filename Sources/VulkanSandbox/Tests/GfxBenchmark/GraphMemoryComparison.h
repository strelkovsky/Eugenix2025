#pragma once

#include <chrono>
#include <format>
#include <optional>
#include <imgui.h>
#include "Render/Vulkan/GraphMemoryCapture.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    class GraphMemoryComparison
    {
        using Capture = GraphMemoryCapture;
        using Frame = Capture::Frame;
        using Block = Capture::Block;
        using Pool = Capture::Pool;
        using State = Capture::State;
        using Path = Capture::Path;

      public:
        Result<> configure(Path directory, std::string_view frames)
        {
            _directory = std::move(directory);
            while (!frames.empty())
            {
                const auto end = frames.find(',');
                const auto token = frames.substr(0, end);
                uint64_t number{};
                const auto last = token.data() + token.size();
                const auto parsed = std::from_chars(token.data(), last, number);
                if (parsed.ec != std::errc{} || parsed.ptr != last || !number || end == frames.size() - 1 ||
                    !_requested.insert(number).second)
                    return fail(ErrorKind::Initialization, "Expected unique positive frame numbers in EUGENIX_BISTRO_MEMORY_CAPTURE");
                if (end == std::string_view::npos)
                    break;
                frames.remove_prefix(end + 1);
            }
            return {};
        }

        Result<> captureRequested(const Frame& frame)
        {
            if (!_requested.empty() && _requested.erase(frame.number))
            {
                const Capture capture{_session, frame};
                EX_TRY(save(capture));
                if (!_a)
                    _a = capture;
            }
            return {};
        }

        // A and B own immutable frame snapshots, independent of the live ring.
        bool controls(const Frame& frame)
        {
            if (ImGui::Button("Set A"))
            {
                _a = Capture{_session, frame};
                _compare = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Set B"))
            {
                _b = Capture{_session, frame};
                _compare = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Save frame"))
                saveButton({_session, frame});
            ImGui::SameLine();
            if (ImGui::Button("Load..."))
            {
                refreshFiles();
                ImGui::OpenPopup("Saved graph snapshots");
            }
            savedFiles();
            ImGui::SameLine();
            ImGui::Checkbox("Compare", &_compare);
            if (!_message.empty())
            {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", _message.c_str());
            }

            if (!_compare)
                return false;
            if (!_a)
            {
                ImGui::TextDisabled("Select a frame and press Set A, or load a saved snapshot as A.");
                return true;
            }

            const auto& target = _b ? _b->frame : frame;
            const auto run = _b ? _b->session : _session;
            if (_left != _a->frame.blocks || _right != target.blocks || _changes.identities != (_a->session == run))
            {
                _left = _a->frame.blocks;
                _right = target.blocks;
                _changes = _a->compare({run, target});
            }
            describe("A", _a->frame, true);
            describe("B", target, _b.has_value());
            if (ImGui::SmallButton("Save A"))
                saveButton(*_a);
            ImGui::SameLine();
            if (ImGui::SmallButton("Save B"))
                saveButton({run, target});
            ImGui::SameLine();
            ImGui::TextDisabled(_changes.identities ? "Matched by block ID" : "Different runs: grouped by shape and state");
            summary(_a->frame, target);
            changes();

            // Apply after rendering so no references to the selected frames dangle.
            if (_follow)
                _b.reset();
            _follow = false;
            return true;
        }

      private:
        Result<> save(const Capture& capture)
        {
            const auto name = std::format("bistro-{}-{:08}.rgmem", capture.session, capture.frame.number);
            const auto path = _directory / name;
            EX_TRY(capture.save(path));
            std::printf("Bistro graph capture | frame=%llu session=%llu blocks=%zu | %ls\n",
                        capture.frame.number, capture.session, capture.frame.blocks->size(), path.c_str());
            return {};
        }

        void saveButton(const Capture& capture)
        {
            const auto result = save(capture);
            _message = result ? std::format("Saved #{}", capture.frame.number) : result.error().message;
        }

        void refreshFiles()
        {
            _files.clear();
            std::error_code ec;
            if (!std::filesystem::exists(_directory, ec) && !ec)
                return;
            std::filesystem::directory_iterator it(_directory, ec);
            while (!ec && it != std::filesystem::directory_iterator{})
            {
                if (it->path().extension() == ".rgmem" && it->is_regular_file(ec))
                    _files.push_back(it->path());
                if (!ec)
                    it.increment(ec);
            }
            std::ranges::sort(_files, std::greater<>{});
            if (ec)
                _message = "Cannot list capture directory";
        }

        void savedFiles()
        {
            ImGui::SetNextWindowSizeConstraints({300, 0}, {720, 420});
            if (!ImGui::BeginPopup("Saved graph snapshots"))
                return;
            const auto directory = _directory.u8string();
            ImGui::TextDisabled("%s", reinterpret_cast<const char*>(directory.c_str()));
            ImGui::Separator();
            if (_files.empty())
                ImGui::TextDisabled("No .rgmem files");
            for (size_t i = 0; i < _files.size(); ++i)
            {
                ImGui::PushID(int(i));
                const bool left = ImGui::SmallButton("Load A");
                ImGui::SameLine();
                const bool right = ImGui::SmallButton("Load B");
                ImGui::SameLine();
                const auto name = _files[i].filename().u8string();
                ImGui::TextUnformatted(reinterpret_cast<const char*>(name.c_str()));
                ImGui::PopID();
                if (left || right)
                {
                    auto result = Capture::load(_files[i]);
                    if (result)
                    {
                        (left ? _a : _b) = std::move(*result);
                        _message = left ? "Loaded A" : "Loaded B";
                        _compare = true;
                    }
                    else
                        _message = result.error().message;
                    ImGui::CloseCurrentPopup();
                    break;
                }
            }
            ImGui::EndPopup();
        }

        void describe(const char* label, const Frame& frame, bool pinned)
        {
            const auto& c = frame.context;
            ImGui::Text("%s  #%llu   %ux%u   %s / %s   AO %s   Bloom %s", label, frame.number,
                        c.width, c.height, c.submission.c_str(), c.shading.c_str(), c.ao.c_str(), c.bloom.c_str());
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::Text("Run %llu", *label == 'A' ? _a->session : _b ? _b->session : _session);
                ImGui::Text("Frame slots %u   Added %llu B   Evicted %llu B", c.slots, frame.added, frame.evicted);
                if (frame.stats.limit != UINT64_MAX)
                    ImGui::Text("Budget %llu B", frame.stats.limit);
                else
                    ImGui::TextUnformatted("Independent limits");
                constexpr const char* names[]{"DOF", "Motion blur", "SSR", "SSGI", "Auto exposure"};
                for (unsigned i = 0; i < std::size(names); ++i)
                    ImGui::Text("%s  %s", names[i], c.effects & (1u << i) ? "on" : "off");
                ImGui::EndTooltip();
            }
            if (*label == 'B')
            {
                ImGui::SameLine();
                if (!pinned)
                    ImGui::TextDisabled("Selected frame");
                else if (ImGui::SmallButton("Follow selection"))
                    _follow = true;
            }
        }

        static void delta(int64_t bytes)
        {
            const auto tint = bytes > 0 ? IM_COL32(255, 158, 111, 255) :
                              bytes < 0 ? IM_COL32(97, 227, 181, 255) : IM_COL32(169, 182, 198, 255);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(tint), "%+lld", bytes);
        }

        static void summary(const Frame& firstFrame, const Frame& secondFrame)
        {
            const auto& a = firstFrame.stats;
            const auto& b = secondFrame.stats;
            const auto pending = [](const Frame& frame)
            {
                VkDeviceSize value{};
                for (const auto& block : *frame.blocks)
                    if (block.state == State::Pending)
                        value += block.bytes;
                return value;
            };
            const auto difference = [](VkDeviceSize first, VkDeviceSize second)
            {
                return double(int64_t(second) - int64_t(first)) / GraphMemoryBudget::MiB;
            };
            const double resident = difference(a.resident.total(), b.resident.total());
            const double active = difference(a.active.total(), b.active.total());
            const double waiting = difference(pending(firstFrame), pending(secondFrame));
            ImGui::SeparatorText("Change   B - A");
            ImGui::Text("MiB    Resident %+.2f    Active %+.2f    Cached %+.2f    In flight %+.2f",
                        resident, active, resident - active - waiting, waiting);
            if (!ImGui::BeginTable("Memory totals", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
                return;
            for (auto heading : {"Bytes", "Resident A", "Resident B", "Resident +/-", "Active +/-", "Inactive +/-"})
                ImGui::TableSetupColumn(heading);
            ImGui::TableHeadersRow();
            const auto row = [](const char* name, VkDeviceSize first, VkDeviceSize second, VkDeviceSize usedA, VkDeviceSize usedB)
            {
                const auto change = int64_t(second) - int64_t(first);
                const auto used = int64_t(usedB) - int64_t(usedA);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::Text("%llu", first);
                ImGui::TableNextColumn();
                ImGui::Text("%llu", second);
                ImGui::TableNextColumn();
                delta(change);
                ImGui::TableNextColumn();
                delta(used);
                ImGui::TableNextColumn();
                delta(change - used);
            };
            row("Images", a.resident.images, b.resident.images, a.active.images, b.active.images);
            row("Buffers", a.resident.buffers, b.resident.buffers, a.active.buffers, b.active.buffers);
            row("Total", a.resident.total(), b.resident.total(), a.active.total(), b.active.total());
            ImGui::EndTable();
        }

        static void describeBlock(const Block& block, size_t count, bool identities)
        {
            if (!count)
                ImGui::TextDisabled("-");
            else if (!identities)
                ImGui::Text("%zu x %s", count, Capture::state(block.state));
            else if (block.slot == SIZE_MAX)
                ImGui::TextUnformatted(Capture::state(block.state));
            else
                ImGui::Text("%s %s %zu", Capture::state(block.state), block.pool == Pool::Images ? "heap" : "slot", block.slot);
        }

        void changes() const
        {
            ImGui::SeparatorText("Changed blocks");
            if (!_changes.identities)
                ImGui::TextDisabled("Grouped by pool, bytes per block, state and region or allocation count.");
            if (_changes.rows.empty())
            {
                ImGui::TextDisabled("No block changes.");
                return;
            }
            if (!ImGui::BeginTable("Changes", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                   ImGuiTableFlags_BordersInnerV, {0, std::max(120.f, ImGui::GetContentRegionAvail().y)}))
                return;
            ImGui::TableSetupScrollFreeze(0, 1);
            for (auto heading : {"Block", "Bytes each", "A", "B", "Bytes +/-"})
                ImGui::TableSetupColumn(heading);
            ImGui::TableHeadersRow();
            for (const auto& row : _changes.rows)
            {
                const auto& key = row.key();
                ImGui::TableNextColumn();
                if (_changes.identities)
                    ImGui::Text("%c%llu", key.pool == Pool::Images ? 'I' : 'B', key.id);
                else
                    ImGui::Text("%s / %zu", key.pool == Pool::Images ? "Image" : "Buffer", key.count);
                ImGui::TableNextColumn();
                ImGui::Text("%llu", key.bytes);
                ImGui::TableNextColumn();
                describeBlock(row.a, row.before, _changes.identities);
                ImGui::TableNextColumn();
                describeBlock(row.b, row.after, _changes.identities);
                ImGui::TableNextColumn();
                delta(row.delta());
            }
            ImGui::EndTable();
        }

        uint64_t _session = uint64_t(std::chrono::system_clock::now().time_since_epoch().count());
        Path _directory;
        std::set<uint64_t> _requested;
        std::vector<Path> _files;
        std::optional<Capture> _a, _b;
        std::shared_ptr<const Capture::History::Map> _left, _right;
        Capture::Comparison _changes;
        std::string _message;
        bool _compare{}, _follow{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
