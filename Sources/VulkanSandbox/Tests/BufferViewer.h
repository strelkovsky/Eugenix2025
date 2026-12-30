#pragma once

#include <climits>
#include <format>
#include <vulkan/vk_enum_string_helper.h>
#include "MeshPreview.h"
#include "ResourceInspector.h"

namespace Eugenix::Vulkan::BufferView
{
    class Viewer
    {
      public:
        bool open{};

        void select(const DrawTrace::Row* row = nullptr, std::string buffer = {})
        {
            _row = row ? *row : DrawTrace::Row{};
            _raw = std::move(buffer);
            _auto = !row && _raw.empty();
            _focus = open = true;
            refresh();
        }

        bool requested() const { return open && _request && !_pending; }
        bool needsTrace() const { return requested() && _auto; }

        void detach()
        {
            _pending.reset();
            _mesh = {};
            _staging.reset();
            _ready = false;
            if (open)
                refresh();
        }

        // All copies belong to one submission. Keep the staging allocation mapped and immutable
        // while browsing, even when the source slots rotate or GPU-driven arguments change.
        void complete(unsigned slot)
        {
            if (_pending)
            {
                if (*_pending != slot)
                    return;
                _pending.reset();
                if (open && !_request)
                {
                    _ready = true;
                    rebuild();
                    std::printf("GPU buffer: %s streams=%zu draws=%zu primitives=%zu bytes=%zu\n",
                                _raw.empty() ? _row.shader.c_str() : _raw.c_str(), _mesh.streams.size(),
                                _mesh.drawCount(), _preview.size(), _staging->size());
                    std::fflush(stdout);
                }
            }
            if (!open && _staging)
                detach();
        }

        void record(const ResourceCatalog& list, const DrawTrace::Frame& trace, const Pipelines::Catalog& catalog,
                    VkDevice device, const VkPhysicalDeviceMemoryProperties& memory, VkCommandBuffer cmd,
                    unsigned slot, uint64_t frame)
        {
            _request = false;
            _frame = frame;
            _mesh = {};
            _staging.reset();
            if (_auto)
            {
                _auto = false;
                const DrawTrace::Row* best{};
                for (const auto& row : trace.rows)
                {
                    if (row.command.kind == Kind::Dispatch)
                        continue;
                    if (row.command.indirect())
                    {
                        best = &row;
                        if (row.command.kind == Kind::Count || row.command.kind == Kind::Mesh)
                            break;
                    }
                    else if (!best && std::ranges::contains(row.resources, Role::Vertex, &DrawTrace::Resource::role))
                        best = &row;
                }
                if (best)
                    _row = *best;
                else
                    for (const auto& entry : list.entries)
                        if (entry.buffer)
                        {
                            _raw = entry.name;
                            break;
                        }
            }
            _mesh.source = _row.command;
            _mesh.indexType = _row.indexType;
            if (_raw.empty())
            {
                const auto it = std::ranges::find_if(catalog.live(), [&](const auto& p) { return p.second.id == _row.pipeline; });
                if (it == catalog.live().end())
                {
                    _error = "No live pipeline for this selection. Choose a buffer or a new draw.";
                    return;
                }
                const auto& state = it->second.state;
                _mesh.attributes = state.attributes;
                _mesh.bindings = state.streams;
                _mesh.topology = state.topology;
                for (size_t i = 0; i < _mesh.attributes.size(); ++i)
                {
                    const auto& a = _mesh.attributes[i];
                    const auto b = std::ranges::find(_mesh.bindings, a.binding, &VkVertexInputBindingDescription::binding);
                    if (b != _mesh.bindings.end() && b->inputRate == VK_VERTEX_INPUT_RATE_VERTEX)
                    {
                        _position = int(i);
                        if (!a.location)
                            break;
                    }
                }
            }

            std::vector<TransferEncoder::BufferRead> copies;
            size_t total = 0;
            const auto add = [&](const std::string& name, Role role, uint32_t binding, size_t offset)
            {
                const auto it = std::ranges::find(list.entries, name, &ResourceCatalog::Entry::name);
                if (it == list.entries.end() || !it->buffer || offset >= it->buffer->size())
                {
                    _error = "Buffer unavailable or offset outside the resource. Choose another draw.";
                    return false;
                }
                size_t length = it->buffer->size() - offset;
                if (role == Role::Counter)
                    length = std::min<size_t>(length, sizeof(uint32_t));
                if (role == Role::Arguments)
                    length = std::min(length, size_t(_row.command.stride) * _row.command.count);
                total = (total + 3) & ~size_t(3);
                if (!length || length > maxBytes - total)
                {
                    _error = "Empty buffer or snapshot larger than 128 MiB. Select a smaller source.";
                    return false;
                }
                copies.push_back({it->buffer, {offset, total, length}});
                _mesh.streams.push_back({name, role, binding, total, length, {}, it->position});
                total += length;
                return true;
            };
            if (!_raw.empty())
            {
                if (!add(_raw, Role::Descriptor, 0, 0))
                    return;
            }
            else
                for (const auto& r : _row.resources)
                    if (r.role != Role::Descriptor && !add(r.name, r.role, r.slot, r.offset))
                        return;
            if (!total)
            {
                _error = "No fixed input buffers for this draw.";
                return;
            }
            auto status = _staging.emplace().init(device, memory, total, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            if (!status)
            {
                _error = status.error().message;
                return;
            }
            auto mapped = _staging->mapped<unsigned char>();
            if (!mapped)
            {
                _error = mapped.error().message;
                return;
            }
            for (auto& s : _mesh.streams)
                s.bytes = mapped->subspan(s.start, s.length);
            // Inspector work must not appear as a read by the sample itself.
            ResourceEvents::Scope quiet(nullptr, cmd);
            const auto copied = TransferEncoder(cmd).readBuffers(copies, *_staging);
            if (!copied)
            {
                _error = copied.error().message;
                return;
            }
            _pending = slot;
        }

        void draw(const ResourceCatalog& list)
        {
            if (!open)
                return;
            if (_focus)
                ImGui::SetNextWindowFocus();
            _focus = false;
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1170.f, size.x - 24), std::min(710.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Buffer Viewer & Mesh Preview    [Ctrl+G]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                ImGui::SetNextItemWidth(std::min(320.f, ImGui::GetContentRegionAvail().x * .35f));
                if (ImGui::BeginCombo("##Buffer", _raw.empty() ? "Select a raw buffer..." : _raw.c_str()))
                {
                    for (const auto& e : list.entries)
                        if (e.buffer && ImGui::Selectable(e.name.c_str(), e.name == _raw))
                            select(nullptr, e.name);
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                if (ImGui::Button("Refresh"))
                    refresh();
                ImGui::SameLine();
                ImGui::TextDisabled("Snapshot #%llu    Ctrl+J to select a draw", _frame);
                if (!_error.empty())
                    ImGui::TextWrapped("%s", _error.c_str());
                else if (!_ready)
                    ImGui::TextDisabled("Waiting for GPU readback...");
                else if (!_raw.empty())
                    rawTable();
                else
                    inspect();
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        static constexpr size_t maxBytes = 128u << 20;
        std::optional<Buffer> _staging;
        std::optional<unsigned> _pending;
        std::string _raw, _error;
        DrawTrace::Row _row;
        bool _focus{}, _auto{}, _request{}, _ready{};
        uint64_t _frame{};
        Mesh _mesh;
        MeshPreview _preview;
        int _draw{}, _instance{}, _position{}, _format{}, _offset{}, _page{}, _stride = 4;
        std::optional<Command> _command;

        void refresh()
        {
            _error.clear();
            _request = true;
            _ready = false;
            _draw = _instance = _position = _page = 0;
            _preview = {};
        }

        void rebuild()
        {
            _preview = {};
            _instance = 0;
            _command = _mesh.draw(_draw);
            if (_command)
                _preview.build(_mesh, *_command, _position);
        }

        static std::string text(const Value& v)
        {
            std::string result;
            for (int i = 0; i < v.components; ++i)
            {
                if (i)
                    result += "  ";
                result += v.integer ? std::to_string(uint32_t(v.data[i])) : std::format("{:.7g}", v.data[i]);
            }
            return result.empty() ? "--" : result;
        }

        template<class F>
        static void table(const char* id, std::initializer_list<const char*> headers, size_t count, F draw)
        {
            if (!ImGui::BeginTable(id, int(headers.size()), ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                    ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV))
                return;
            ImGui::TableSetupScrollFreeze(0, 1);
            for (auto header : headers)
                ImGui::TableSetupColumn(header);
            ImGui::TableHeadersRow();
            ImGuiListClipper clipper;
            clipper.Begin(int(std::min<size_t>(count, INT_MAX)));
            while (clipper.Step())
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    draw(uint32_t(i));
                }
            ImGui::EndTable();
        }

        void rawTable()
        {
            static constexpr VkFormat formats[] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
                VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32_UINT, VK_FORMAT_R16_UINT,
                VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_R32G32B32A32_UINT};
            static constexpr int widths[] = {4, 8, 12, 16, 4, 2, 4, 4, 4, 16};
            const auto bytes = _mesh.streams.front().bytes;
            ImGui::SetNextItemWidth(210);
            if (ImGui::Combo("Format", &_format, "Float\0Float2\0Float3\0Float4\0Uint32\0Uint16\0Half2\0UNorm8x4\0SNorm8x4\0Uint32x4\0"))
                _stride = widths[_format];
            ImGui::SameLine();
            ImGui::SetNextItemWidth(135);
            ImGui::InputInt("Offset", &_offset);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120);
            ImGui::InputInt("Stride", &_stride);
            _offset = std::clamp(_offset, 0, int(bytes.size()));
            _stride = std::clamp(_stride, 1, int(maxBytes));
            const auto count = records(bytes, _offset, _stride, widths[_format]);
            constexpr size_t pageSize = 65536;
            ImGui::Text("%zu bytes    %zu records    %s", bytes.size(), count, string_VkFormat(formats[_format]));
            if (count > pageSize)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(130);
                ImGui::InputInt("Page", &_page);
            }
            _page = std::clamp(_page, 0, count ? int((count - 1) / pageSize) : 0);
            const size_t first = _page * pageSize;
            table("Decoded", {"Row", "Byte offset", "Value"}, std::min(count - first, pageSize), [&](uint32_t i)
            {
                i += uint32_t(first);
                const size_t offset = _offset + size_t(i) * _stride;
                ImGui::Text("%u", i);
                ImGui::TableNextColumn();
                ImGui::Text("%zu", offset);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(text(decode(bytes, offset, formats[_format])).c_str());
            });
        }

        void inspect()
        {
            ImGui::TextColored({.36f, .77f, 1, 1}, "%s   /   %s", DrawTrace::name(_row.command.kind), _row.shader.c_str());
            const int count = int(_mesh.drawCount());
            if (!count)
            {
                ImGui::TextDisabled("No complete indirect commands in this snapshot.");
                return;
            }
            if (_mesh.source.indirect())
            {
                ImGui::SetNextItemWidth(150);
                if (ImGui::InputInt("Draw", &_draw))
                {
                    _draw = std::clamp(_draw, 0, count - 1);
                    rebuild();
                }
                ImGui::SameLine();
                ImGui::Text("   %d draws    Stride %u bytes", count, _mesh.source.stride);
                if (_mesh.source.kind == Kind::Count)
                {
                    ImGui::SameLine();
                    uint32_t gpuCount{};
                    read(_mesh.data(Role::Counter), 0, gpuCount);
                    ImGui::TextDisabled("Counter %u    Limit %u", gpuCount, _mesh.source.count);
                }
            }
            if (!_command)
                return;
            if (_command->kind == Kind::Mesh)
            {
                indirectTable();
                return;
            }
            const auto& c = *_command;
            ImGui::Text("%u %s    First %u    Base %+d    %u instances    First instance %u",
                        c.count, c.indexed() ? "indices" : "vertices", c.first, c.base, c.instances, c.firstInstance);
            ImGui::BeginChild("Data", {ImGui::GetContentRegionAvail().x * .51f, 0}, ImGuiChildFlags_Borders);
            if (ImGui::BeginTabBar("Buffers"))
            {
                if (ImGui::BeginTabItem("Attributes"))
                {
                    attributes();
                    ImGui::EndTabItem();
                }
                if (c.indexed() && ImGui::BeginTabItem("Indices"))
                {
                    indices();
                    ImGui::EndTabItem();
                }
                if (_mesh.source.indirect() && ImGui::BeginTabItem("Indirect"))
                {
                    indirectTable();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("Object space", {}, ImGuiChildFlags_Borders);
            _preview.show();
            ImGui::EndChild();
        }

        void attributes()
        {
            if (_mesh.attributes.empty())
            {
                ImGui::TextDisabled("No fixed vertex attributes.");
                return;
            }
            const auto& c = *_command;
            ImGui::SetNextItemWidth(115);
            if (ImGui::InputInt("Instance", &_instance))
                _instance = std::clamp(_instance, 0, int(std::min<uint32_t>(c.instances ? c.instances - 1 : 0, INT_MAX)));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90);
            const auto current = std::to_string(_mesh.attributes[_position].location);
            if (ImGui::BeginCombo("Position location", current.c_str()))
            {
                for (size_t i = 0; i < _mesh.attributes.size(); ++i)
                {
                    const auto& attr = _mesh.attributes[i];
                    const auto stream = std::ranges::find(_mesh.bindings, attr.binding, &VkVertexInputBindingDescription::binding);
                    if (stream != _mesh.bindings.end() && stream->inputRate == VK_VERTEX_INPUT_RATE_VERTEX &&
                        ImGui::Selectable(std::to_string(attr.location).c_str(), i == _position))
                    {
                        _position = int(i);
                        _preview.build(_mesh, c, i);
                    }
                }
                ImGui::EndCombo();
            }
            for (const auto& a : _mesh.attributes)
            {
                const auto b = std::ranges::find(_mesh.bindings, a.binding, &VkVertexInputBindingDescription::binding);
                if (b != _mesh.bindings.end())
                    ImGui::TextDisabled("L%u  B%u  +%u / %u  %s  %s", a.location, a.binding, a.offset, b->stride,
                                        b->inputRate == VK_VERTEX_INPUT_RATE_INSTANCE ? "inst" : "vert", string_VkFormat(a.format));
            }
            const bool packed = std::ranges::any_of(_mesh.streams, [](const auto& stream) { return bool(stream.position); });
            const int columns = int(_mesh.attributes.size()) + 2 + int(packed);
            if (!ImGui::BeginTable("Attributes", columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                    ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX))
                return;
            ImGui::TableSetupScrollFreeze(2, 1);
            ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthFixed, 52);
            ImGui::TableSetupColumn("Vertex", ImGuiTableColumnFlags_WidthFixed, 61);
            if (packed)
                ImGui::TableSetupColumn("Decoded XYZ", ImGuiTableColumnFlags_WidthFixed, 246);
            for (const auto& a : _mesh.attributes)
                ImGui::TableSetupColumn(std::format("L{}", a.location).c_str(), ImGuiTableColumnFlags_WidthFixed,
                                        a.format == VK_FORMAT_R32G32B32A32_UINT ? 332.f : 226.f);
            ImGui::TableHeadersRow();
            ImGuiListClipper clipper;
            clipper.Begin(int(std::min<uint32_t>(c.count, INT_MAX)));
            while (clipper.Step())
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    const auto index = _mesh.vertex(c, i);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", i);
                    ImGui::TableNextColumn();
                    if (index)
                        ImGui::Text("%u", *index);
                    else
                        ImGui::TextDisabled("--");
                    if (packed)
                    {
                        ImGui::TableNextColumn();
                        if (index)
                            if (const auto p = _mesh.position(_mesh.attributes[_position], *index))
                                ImGui::Text("%.7g  %.7g  %.7g", p->x, p->y, p->z);
                    }
                    for (const auto& a : _mesh.attributes)
                    {
                        ImGui::TableNextColumn();
                        if (index)
                        {
                            const auto value = _mesh.attribute(a, *index, uint64_t(c.firstInstance) + _instance);
                            ImGui::TextUnformatted(text(value).c_str());
                        }
                    }
                }
            ImGui::EndTable();
        }

        void indices() const
        {
            const auto& c = *_command;
            ImGui::TextDisabled("%s", string_VkIndexType(_mesh.indexType));
            table("Index data", {"Item", "Index slot", "Raw index", "Vertex"}, c.count, [&](uint32_t i)
            {
                const size_t slot = size_t(c.first) + i;
                ImGui::Text("%u", i);
                ImGui::TableNextColumn();
                ImGui::Text("%zu", slot);
                ImGui::TableNextColumn();
                if (auto raw = _mesh.index(slot))
                    ImGui::Text("%u", *raw);
                ImGui::TableNextColumn();
                if (auto actual = _mesh.vertex(c, i))
                    ImGui::Text("%u", *actual);
            });
        }

        void indirectTable()
        {
            const bool mesh = _mesh.source.kind == Kind::Mesh;
            if (mesh)
                ImGui::TextWrapped("Mesh task groups. Geometry is generated by shaders and has no fixed vertex stream.");
            const std::initializer_list<const char*> groups{"Draw", "X", "Y", "Z"};
            const std::initializer_list<const char*> indexed{"Draw", "Indices", "Instances", "First", "Base", "First inst."};
            table("Indirect records", mesh ? groups : indexed, _mesh.drawCount(), [&](uint32_t i)
            {
                const auto args = _mesh.draw(i);
                if (!args)
                    return;
                if (ImGui::Selectable(std::to_string(i).c_str(), int(i) == _draw, ImGuiSelectableFlags_SpanAllColumns))
                {
                    _draw = int(i);
                    rebuild();
                }
                const auto field = [](auto value) { ImGui::TableNextColumn(); ImGui::Text("%s", std::to_string(value).c_str()); };
                if (mesh)
                {
                    field(args->groups.width);
                    field(args->groups.height);
                    field(args->groups.depth);
                }
                else
                {
                    field(args->count);
                    field(args->instances);
                    field(args->first);
                    field(args->base);
                    field(args->firstInstance);
                }
            });
        }
    };
} // namespace Eugenix::Vulkan::BufferView
