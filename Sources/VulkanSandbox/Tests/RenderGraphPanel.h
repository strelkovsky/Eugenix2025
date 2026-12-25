#pragma once

#include <cmath>
#include "RenderGraph.h"
#include "DrawInspector.h"

namespace Eugenix::Vulkan
{
    class RenderGraphPanel
    {
        using Graph = RenderGraph;
        using Kind = Graph::Kind;
        using View = Graph::View;
        using Node = Graph::Node;
        using Frame = ResourceHistory::Frame;

      public:
        bool open{};
        std::string viewHistory;

        void select(std::string name = {}, size_t pass = 0)
        {
            _resource = std::move(name);
            _pass = pass;
            _selected = Graph::none;
            _frame = Graph::none;
            _filter.Clear();
            _fit = _focus = open = true;
        }

        void reset()
        {
            _model = {};
            _frame = _selected = Graph::none;
            _pass = 0;
            _resource.clear();
            _fit = true;
        }

        void draw(const ResourceHistory& history, int& cursor, DrawInspector& draws, auto toolbar)
        {
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1510.f, size.x - 24), std::min(860.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            if (_focus)
                ImGui::SetNextWindowFocus();
            _focus = false;
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.059f, .08f, .11f, 1));
            if (ImGui::Begin("Render Graph    [Ctrl+N]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                if (!history.size())
                    ImGui::TextDisabled("Waiting for a full frame...");
                else
                {
                    toolbar();
                    const auto& f = history.at(cursor);
                    if (_frame != f.calls.number)
                        update(f);
                    if (_model.nodes.empty())
                        ImGui::TextDisabled("No recorded passes.");
                    else
                    {
                        controls();
                        canvas();
                        details(f, draws);
                    }
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        Graph _model;
        uint64_t _frame = Graph::none;
        size_t _selected = Graph::none, _pass{};
        ImGuiTextFilter _filter;
        std::string _resource;
        int _mode{};
        bool _fit = true, _focus{};
        float _zoom = 1;
        ImVec2 _pan{};

        static bool shortcut(ImGuiKey key)
        {
            return ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl &&
                   !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(key, false);
        }

        static const char* type(Kind kind)
        {
            constexpr const char* names[] = {"GRAPHICS", "COMPUTE", "TRANSFER", "SCREEN"};
            return names[size_t(kind)];
        }

        static ImU32 color(Kind kind)
        {
            constexpr ImU32 colors[] = {IM_COL32(105, 193, 255, 255), IM_COL32(75, 222, 184, 255),
                                        IM_COL32(245, 180, 98, 255), IM_COL32(198, 161, 255, 255)};
            return colors[size_t(kind)];
        }

        static std::string title(const Node& n)
        {
            return n.pass ? std::format("#{:02}  {}", n.pass, n.name) : n.name;
        }

        void update(const Frame& f)
        {
            const bool initial = _frame == Graph::none;
            _frame = f.calls.number;
            const auto prior = _selected < _model.nodes.size() ? _model.nodes[_selected].name : std::string{};
            _model.build(f);
            if (_model.nodes.empty())
                return;

            // Upload groups can disappear after frame 0. Keep the chosen pass rather than a vector index.
            size_t choice = 0;
            int best = -1;
            for (size_t i = 0; i < _model.nodes.size(); ++i)
            {
                const auto& n = _model.nodes[i];
                const int in = int(n.incoming.size()), out = int(n.outgoing.size());
                int score = 3 * std::min(4, std::min(in, out)) + std::min(4, in + out) - std::max(0, std::max(in, out) - 4) * 3;
                if (_pass && n.pass == _pass && (prior.empty() || prior == n.name))
                    score = 100;
                else if (n.name == prior && (_resource.empty() || n.reads.contains(_resource) || n.writes.contains(_resource)))
                    score = 80;
                else if (!_resource.empty() && (n.writes.contains(_resource) || n.reads.contains(_resource) ||
                                               n.unknown.contains(_resource)))
                    score = n.writes.contains(_resource) ? 70 : 60;
                else if (!initial && !_pass && _selected == i && !n.pass)
                    score = 100;
                if (score > best)
                {
                    choice = i;
                    best = score;
                }
            }
            if (prior != _model.nodes[choice].name && !initial)
                _fit = true;
            _selected = choice;
            _pass = _model.nodes[choice].pass;
            if (initial)
            {
                _mode = int(_model.nodes.size() <= 5 && _resource.empty() ? View::All : View::Neighbors);
                std::printf("Render graph: frame=%llu passes=%zu nodes=%zu edges=%zu omitted=%zu\n",
                            _frame, f.calls.passes.size(), _model.nodes.size(), _model.edges.size(), f.omitted);
                for (size_t i = 0; i < std::min<size_t>(_model.edges.size(), 12); ++i)
                {
                    const auto& e = _model.edges[i];
                    std::printf("  Graph edge %zu -> %zu via %s (%zu)\n", _model.nodes[e.from].pass,
                                _model.nodes[e.to].pass, e.resources.begin()->c_str(), e.resources.size());
                }
                std::fflush(stdout);
            }
        }

        void choose(size_t id)
        {
            _selected = id;
            _pass = _model.nodes[id].pass;
            _resource.clear();
            _fit = true;
        }

        void controls()
        {
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x * .35f, 390.f));
            if (ImGui::BeginCombo("##Pass", title(_model.nodes[_selected]).c_str(), ImGuiComboFlags_HeightLarge))
            {
                if (ImGui::IsWindowAppearing())
                    ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(-1);
                if (ImGui::InputTextWithHint("##Find", "Find pass or resource...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                    _filter.Build();
                const auto match = [&](const std::string& value) { return _filter.PassFilter(value.c_str()); };
                for (size_t i = 0; i < _model.nodes.size(); ++i)
                {
                    const auto& n = _model.nodes[i];
                    const auto name = title(n);
                    if (!_filter.IsActive() || match(name) || std::ranges::any_of(n.reads, match) ||
                        std::ranges::any_of(n.writes, match) || std::ranges::any_of(n.unknown, match))
                    {
                        ImGui::PushStyleColor(ImGuiCol_Text, color(n.kind));
                        if (ImGui::Selectable(name.c_str(), _selected == i))
                            choose(i);
                        ImGui::PopStyleColor();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(136);
            if (ImGui::Combo("##View", &_mode, "Neighbors\0All passes\0Upstream\0Downstream\0"))
                _fit = true;
            ImGui::SameLine();
            if (ImGui::Button("Fit"))
                _fit = true;
            ImGui::SameLine();
            ImGui::TextDisabled("%zu links   |   Click pass   Drag to pan   Wheel to zoom", _model.edges.size());
        }

        struct Position
        {
            int column{}, row{};
            ImVec2 min{}, max{};
        };
        static constexpr float width = 228, height = 114, stepX = 315, stepY = 138;

        void canvas()
        {
            const auto& nodes = _model.nodes;
            const auto view = View(_mode);
            const auto shown = _model.visible(_selected, view);
            std::vector<Position> positions(nodes.size());
            std::vector<int> counts(1);
            int rows = 1;
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                if (!shown[i])
                    continue;
                auto& p = positions[i];
                if (view == View::Neighbors)
                {
                    const bool left = !nodes[_selected].incoming.empty();
                    p.column = i < _selected ? 0 : int(left) + int(i > _selected);
                }
                else
                    for (auto k : nodes[i].incoming)
                    {
                        const auto from = _model.edges[k].from;
                        if (shown[from])
                            p.column = std::max(p.column, positions[from].column + 1);
                    }
                if (p.column >= int(counts.size()))
                    counts.resize(p.column + 1);
                p.row = counts[p.column]++;
                rows = std::max(rows, p.row + 1);
            }

            const auto avail = ImGui::GetContentRegionAvail();
            const ImVec2 size{std::max(1.f, avail.x), std::max(160.f, avail.y - 184.f)};
            const auto start = ImGui::GetCursorScreenPos();
            const ImVec2 end{start.x + size.x, start.y + size.y};
            const ImVec2 center{start.x + .5f * size.x, start.y + .5f * size.y};
            const float spanX = width + (counts.size() - 1) * stepX;
            const float spanY = height + (rows - 1) * stepY;
            // Upload and probe passes vanish after startup. Track layout changes until the user pans or zooms.
            if (_fit)
            {
                _zoom = std::clamp(std::min((size.x - 52) / spanX, (size.y - 56) / spanY), .045f, 1.24f);
                _pan = {};
            }
            ImGui::InvisibleButton("##Graph", size);
            const auto& io = ImGui::GetIO();
            const auto mouse = io.MousePos;
            const bool hover = ImGui::IsItemHovered();
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                _fit = false;
                _pan.x += io.MouseDelta.x;
                _pan.y += io.MouseDelta.y;
            }
            if (hover && io.MouseWheel)
            {
                _fit = false;
                const float zoom = std::clamp(_zoom * std::pow(1.18f, io.MouseWheel), .045f, 2.f);
                _pan.x += (mouse.x - center.x - _pan.x) * (1 - zoom / _zoom);
                _pan.y += (mouse.y - center.y - _pan.y) * (1 - zoom / _zoom);
                _zoom = zoom;
            }

            auto* draw = ImGui::GetWindowDrawList();
            draw->PushClipRect(start, end, true);
            draw->AddRectFilled(start, end, IM_COL32(5, 9, 15, 255));
            for (float x = start.x + std::fmod(_pan.x, 32.f); x < end.x; x += 32)
                draw->AddLine({x, start.y}, {x, end.y}, IM_COL32(10, 16, 25, 255));
            for (float y = start.y + std::fmod(_pan.y, 32.f); y < end.y; y += 32)
                draw->AddLine({start.x, y}, {end.x, y}, IM_COL32(10, 16, 25, 255));

            size_t hovered = Graph::none;
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                if (!shown[i])
                    continue;
                auto& p = positions[i];
                const float x = center.x + _pan.x + (p.column * stepX - spanX * .5f) * _zoom;
                const float y = center.y + _pan.y + ((p.row - .5f * (counts[p.column] - 1)) * stepY - height * .5f) * _zoom;
                p.min = {x, y};
                p.max = {x + width * _zoom, y + height * _zoom};
                if (hover && ImGui::IsMouseHoveringRect(p.min, p.max))
                    hovered = i;
            }
            const Graph::Edge* underMouse = nullptr;
            const auto focus = hovered == Graph::none ? _selected : hovered;
            for (bool bright : {false, true})
                for (const auto& edge : _model.edges)
                {
                    if (!shown[edge.from] || !shown[edge.to] || (edge.from == focus || edge.to == focus) != bright)
                        continue;
                    if (view == View::Neighbors && edge.from != _selected && edge.to != _selected)
                        continue;
                    const auto& a = positions[edge.from];
                    const auto& b = positions[edge.to];
                    const ImVec2 from{a.max.x, (a.min.y + a.max.y) * .5f};
                    const ImVec2 to{b.min.x, (b.min.y + b.max.y) * .5f};
                    const float bend = (to.x - from.x) * .48f;
                    if (hover && hovered == Graph::none && mouse.x >= from.x && mouse.x <= to.x &&
                        mouse.y >= std::min(from.y, to.y) - 6 && mouse.y <= std::max(from.y, to.y) + 6 &&
                        hitCurve(from, to, bend, mouse))
                        underMouse = &edge;
                    const bool marked = underMouse == &edge || (!_resource.empty() && edge.resources.contains(_resource));
                    const auto tint = marked ? IM_COL32(255, 190, 75, 255) :
                                      bright ? color(nodes[edge.from].kind) : IM_COL32(56, 83, 117, 200);
                    draw->AddBezierCubic(from, {from.x + bend, from.y}, {to.x - bend, to.y}, to, tint, bright ? 2.5f : 1.4f);
                    const float tip = std::min(10.f, _zoom * 11);
                    draw->AddTriangleFilled(to, {to.x - tip, to.y - tip * .55f}, {to.x - tip, to.y + tip * .55f}, tint);
                    if (bright && edge.resources.size() > 1 && _zoom > .65f)
                    {
                        const ImVec2 mid{(from.x + to.x) * .5f, (from.y + to.y) * .5f};
                        const auto count = std::to_string(edge.resources.size());
                        draw->AddCircleFilled(mid, 10, IM_COL32(6, 12, 21, 255));
                        draw->AddCircle(mid, 10, tint);
                        draw->AddText({mid.x - ImGui::CalcTextSize(count.c_str()).x * .5f, mid.y - 6}, tint, count.c_str());
                    }
                }

            for (size_t i = 0; i < nodes.size(); ++i)
                if (shown[i] && ImGui::IsRectVisible(positions[i].min, positions[i].max))
                    card(draw, positions[i], i, hovered == i);
            draw->AddText({start.x + 10, start.y + 8}, IM_COL32(152, 173, 194, 255),
                          std::format("{}%    {} / {} nodes", int(_zoom * 100), std::ranges::count(shown, true), nodes.size()).c_str());
            draw->PopClipRect();

            const auto drag = ImGui::GetMouseDragDelta();
            const bool clicked = ImGui::IsItemDeactivated() && !drag.x && !drag.y;
            if (underMouse && !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                ImGui::BeginTooltip();
                ImGui::Text("%s  ->  %s", title(nodes[underMouse->from]).c_str(), title(nodes[underMouse->to]).c_str());
                for (const auto& name : underMouse->resources)
                    ImGui::BulletText("%s", name.c_str());
                if (underMouse->resources.size() == 1 && *underMouse->resources.begin() != Graph::swapchain)
                {
                    ImGui::TextDisabled("Click for resource history");
                    if (clicked)
                        viewHistory = *underMouse->resources.begin();
                }
                else
                {
                    ImGui::TextDisabled("Click to select the consuming pass");
                    if (clicked)
                        choose(underMouse->to);
                }
                ImGui::EndTooltip();
            }
            if (hovered != Graph::none && !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                if (clicked)
                    choose(hovered);
                const auto& n = nodes[hovered];
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(title(n).c_str());
                for (auto e : n.incoming)
                {
                    const auto& link = _model.edges[e];
                    ImGui::TextDisabled("From %s", title(nodes[link.from]).c_str());
                    for (const auto& name : link.resources)
                        ImGui::BulletText("%s", name.c_str());
                }
                ImGui::EndTooltip();
            }
        }

        // The curve is monotone in X. Test against the same cubic used for drawing, in screen pixels.
        static bool hitCurve(ImVec2 a, ImVec2 b, float bend, ImVec2 mouse)
        {
            float low = 0, high = 1;
            for (int i = 0; i < 13; ++i)
            {
                const float t = .5f * (low + high);
                const float s = t * t * (3 - 2 * t);
                const float x = a.x + s * (b.x - a.x) + 3 * bend * t * (1 - t) * (1 - 2 * t);
                const float y = a.y + s * (b.y - a.y);
                if (std::abs(mouse.x - x) <= 6 && std::abs(mouse.y - y) <= 6)
                    return true;
                if (mouse.x < x)
                    high = t;
                else
                    low = t;
            }
            return false;
        }

        void card(ImDrawList* draw, const Position& p, size_t i, bool hovered) const
        {
            const auto& n = _model.nodes[i];
            const bool selected = i == _selected;
            const auto tint = color(n.kind);
            const auto pos = [&](float x, float y) { return ImVec2{p.min.x + x * _zoom, p.min.y + y * _zoom}; };
            const auto ink = IM_COL32(236, 243, 253, 255);
            const auto muted = IM_COL32(167, 189, 212, 255);
            draw->AddRectFilled(p.min, p.max, selected ? IM_COL32(14, 33, 54, 255) : IM_COL32(9, 17, 29, 255), 6 * _zoom);
            draw->AddRectFilled(p.min, pos(width, 27), (tint & 0x00ffffff) | IM_COL32(0,0,0,32),
                                6 * _zoom, ImDrawFlags_RoundCornersTop);
            draw->AddRect(p.min, p.max, selected || hovered ? ink : tint, 6 * _zoom, 0, selected ? 2.4f : 1.f);
            if (_zoom < .28f)
            {
                draw->AddRectFilled(pos(10, 48), pos(width - 10, 64), tint);
                return;
            }

            const auto text = [&](float x, float y, ImU32 c, std::string value)
            {
                const float fontSize = std::max(10.f, std::round(ImGui::GetFontSize() * _zoom));
                const auto maxChars = size_t((width - x - 5) * _zoom * ImGui::GetFontSize() /
                                             (fontSize * ImGui::CalcTextSize("M").x));
                if (value.size() > maxChars && maxChars > 3)
                    value = value.substr(0, maxChars - 3) + "...";
                draw->AddText(ImGui::GetFont(), fontSize, pos(x, y), c, value.c_str());
            };
            draw->PushClipRect(p.min, p.max, true);
            if (_zoom < .55f)
            {
                text(11, 15, tint, n.pass ? std::format("#{:02} {}", n.pass, type(n.kind)) : type(n.kind));
                text(11, 60, ink, n.name);
                draw->PopClipRect();
                return;
            }
            text(11, 7, tint, n.pass ? std::format("#{:02}   {}", n.pass, type(n.kind)) : type(n.kind));
            text(165, 7, muted, std::format("{} cmd", n.commands.size()));
            text(11, 37, ink, n.name);
            draw->AddLine(pos(11, 62), pos(width - 11, 62), IM_COL32(64, 87, 111, 255));
            const auto line = [&](const char* prefix, const Graph::Names& names, bool input)
            {
                if (names.empty())
                    return std::string(prefix) + "-";
                const auto first = input ? std::ranges::find_if(names, [&](const auto& name)
                    { return !n.external.contains(name); }) : names.begin();
                const auto& name = names.contains(_resource) ? _resource : first != names.end() ? *first : *names.begin();
                return prefix + name + (names.size() > 1 ? std::format(" +{}", names.size() - 1) : "");
            };
            const Graph::Names* inputs = &n.reads;
            const Graph::Names* outputs = &n.writes;
            if (View(_mode) == View::Neighbors)
            {
                for (auto e : n.incoming)
                    if (_model.edges[e].from == _selected)
                        inputs = &_model.edges[e].resources;
                for (auto e : n.outgoing)
                    if (_model.edges[e].to == _selected)
                        outputs = &_model.edges[e].resources;
            }
            text(11, 71, muted, line("IN   ", *inputs, true));
            text(11, 90, tint, line("OUT  ", *outputs, false));
            draw->PopClipRect();
        }

        void details(const Frame& f, DrawInspector& draws)
        {
            const auto& n = _model.nodes[_selected];
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color(n.kind)), "%s", title(n).c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("   %zu producers    %zu consumers    |    Click resource for history", n.incoming.size(), n.outgoing.size());
            const bool inspect = shortcut(ImGuiKey_O);
            bool first = true;
            const auto resource = [&](const std::string& name, const char* hint)
            {
                if (name == Graph::swapchain)
                {
                    ImGui::TextDisabled("Swapchain");
                    return;
                }
                if (ImGui::Selectable(name.c_str(), name == _resource) || (first && inspect))
                    viewHistory = name;
                first = false;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s\n%s", name.c_str(), hint);
            };
            if (ImGui::BeginTable("Details", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
            {
                ImGui::TableNextColumn();
                ImGui::SeparatorText("Outputs");
                ImGui::BeginChild("Writes", {0, 111});
                for (const auto& name : n.writes)
                    resource(name, "Written by this pass");
                if (n.writes.empty())
                    ImGui::TextDisabled("No known outputs");
                ImGui::EndChild();
                ImGui::TableNextColumn();
                ImGui::SeparatorText("Inputs / storage");
                ImGui::BeginChild("Reads", {0, 111});
                for (const auto& name : n.reads)
                {
                    const bool external = n.external.contains(name);
                    if (external)
                        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(151, 174, 197, 255));
                    resource(name, external ? "No recorded producer for at least one range" : "Read by this pass");
                    if (external)
                        ImGui::PopStyleColor();
                }
                ImGui::PushID("Unknown");
                for (const auto& name : n.unknown)
                {
                    ImGui::TextDisabled("?");
                    ImGui::SameLine();
                    resource(name, "Storage binding with unknown direction");
                }
                ImGui::PopID();
                ImGui::EndChild();
                ImGui::TableNextColumn();
                ImGui::SeparatorText("Commands   Ctrl+Enter");
                ImGui::BeginChild("Commands", {0, 111});
                if (n.commands.empty())
                    ImGui::TextDisabled("No draw or dispatch");
                ImGuiListClipper clipper;
                clipper.Begin(int(n.commands.size()));
                if (!n.commands.empty() && shortcut(ImGuiKey_Enter))
                    draws.select(f.calls, n.commands.front());
                while (clipper.Step())
                    for (int j = clipper.DisplayStart; j < clipper.DisplayEnd; ++j)
                    {
                        const auto i = n.commands[j];
                        const auto& row = f.calls.rows[i];
                        if (ImGui::Selectable(std::format("#{}  {}", i + 1, DrawTrace::name(row.command.kind)).c_str()))
                            draws.select(f.calls, i);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Pipeline #%llu   %s", row.pipeline, row.shader.c_str());
                    }
                ImGui::EndChild();
                ImGui::EndTable();
            }
        }
    };
} // namespace Eugenix::Vulkan
