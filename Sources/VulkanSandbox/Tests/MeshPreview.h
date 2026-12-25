#pragma once

#include <imgui.h>
#include "BufferDecode.h"

namespace Eugenix::Vulkan::BufferView
{
    // Object-space preview. Project only the selected input geometry, without running sample shaders.
    class MeshPreview
    {
        static constexpr size_t limit = 4096;

        struct Primitive
        {
            glm::vec3 a{}, b{}, c{};
        };

        std::vector<Primitive> _geometry, _rotated;
        glm::vec3 _center{};
        float _radius = 1.f;
        float _yaw{}, _pitch{}, _zoom{};
        ImVec2 _pan{};
        int _corners{};
        bool _wire = true, _solid = true, _partial{};
        const char* _reason{};

        void fit()
        {
            _pan = {};
            _zoom = 1.f;
            _yaw = .55f;
            _pitch = -.34f;
        }

        glm::vec3 rotate(glm::vec3 p) const
        {
            const float x = p.x * std::cos(_yaw) + p.z * std::sin(_yaw);
            const float z = p.z * std::cos(_yaw) - p.x * std::sin(_yaw);
            return {x, p.y * std::cos(_pitch) - z * std::sin(_pitch), p.y * std::sin(_pitch) + z * std::cos(_pitch)};
        }

      public:
        size_t size() const { return _geometry.size(); }

        void build(const Mesh& mesh, const Command& draw, size_t position)
        {
            _geometry.clear();
            _partial = false;
            _reason = "No vertex position. Mesh shaders and vertex pulling require shader-specific decoding.";
            if (position >= mesh.attributes.size() || draw.kind == Kind::Mesh)
                return;
            _reason = "No complete primitives in this draw.";
            if (!draw.count || !draw.instances)
                return;
            const auto& attr = mesh.attributes[position];
            uint32_t step = 1;
            switch (mesh.topology)
            {
                case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST: _corners = step = 3; break;
                case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:
                case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN: _corners = 3; break;
                case VK_PRIMITIVE_TOPOLOGY_LINE_LIST: _corners = step = 2; break;
                case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP: _corners = 2; break;
                case VK_PRIMITIVE_TOPOLOGY_POINT_LIST: _corners = 1; break;
                default:
                    _reason = "Preview supports triangles, lines and points. See the input data in the tables.";
                    return;
            }
            glm::vec3 low(1e16f), high(-1e16f);
            for (uint32_t i = 0; i + _corners <= draw.count; i += step)
            {
                if (_geometry.size() == limit)
                {
                    _partial = true;
                    break;
                }
                glm::vec3 points[3]{};
                for (int j = 0; j < _corners; ++j)
                {
                    const auto item = !j && mesh.topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN ? 0u : i + j;
                    const auto index = mesh.vertex(draw, item);
                    const auto point = index ? mesh.position(attr, *index) : std::nullopt;
                    if (!point)
                    {
                        _geometry.clear();
                        _reason = "Invalid index, unsupported position or vertex outside the snapshot.";
                        return;
                    }
                    points[j] = *point;
                    low = glm::min(low, *point);
                    high = glm::max(high, *point);
                }
                _geometry.push_back({points[0], points[1], points[2]});
            }
            _center = (low + high) * .5f;
            _radius = std::max(1e-12f, glm::length(high - low) * .5f);
            fit();
            if (attr.format == VK_FORMAT_R32G32_SFLOAT)
                _yaw = _pitch = 0;
        }

        void show()
        {
            if (_geometry.empty())
            {
                ImGui::TextWrapped("%s", _reason);
                return;
            }
            if (ImGui::Button("Fit"))
                fit();
            ImGui::SameLine();
            ImGui::Text("%zu %s%s", size(), _corners == 3 ? "triangles" : _corners == 2 ? "lines" : "points",
                        _partial ? " (partial)" : "");
            if (_corners == 3)
            {
                ImGui::SameLine();
                ImGui::Checkbox("Solid", &_solid);
                ImGui::SameLine();
                ImGui::Checkbox("Edges", &_wire);
                if (!_solid && !_wire)
                    _wire = true;
            }
            ImGui::TextDisabled("Drag to orbit   /   Right drag to pan   /   Wheel to zoom");
            const auto origin = ImGui::GetCursorScreenPos();
            auto extent = ImGui::GetContentRegionAvail();
            extent.x = std::max(1.f, extent.x);
            extent.y = std::max(100.f, extent.y);
            ImGui::InvisibleButton("##Orbit", extent, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            const auto& io = ImGui::GetIO();
            if (ImGui::IsItemActive())
            {
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                {
                    _yaw += io.MouseDelta.x * .012f;
                    _pitch += io.MouseDelta.y * .012f;
                }
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Right))
                {
                    _pan.x += io.MouseDelta.x;
                    _pan.y += io.MouseDelta.y;
                }
            }
            if (ImGui::IsItemHovered())
                _zoom = std::clamp(_zoom * std::pow(1.15f, io.MouseWheel), .08f, 20.f);
            auto* canvas = ImGui::GetWindowDrawList();
            const ImVec2 end{origin.x + extent.x, origin.y + extent.y};
            canvas->PushClipRect(origin, end, true);
            canvas->AddRectFilled(origin, end, IM_COL32(18, 27, 38, 255));
            for (float x = origin.x; x < end.x; x += 32)
                canvas->AddLine({x, origin.y}, {x, end.y}, IM_COL32(32, 45, 59, 255));
            for (float y = origin.y; y < end.y; y += 32)
                canvas->AddLine({origin.x, y}, {end.x, y}, IM_COL32(32, 45, 59, 255));
            const float scale = .45f * std::min(extent.x, extent.y) * _zoom;
            const auto screen = [&](glm::vec3 p)
            {
                return ImVec2{origin.x + extent.x * .5f + _pan.x + scale * p.x,
                              origin.y + extent.y * .5f + _pan.y - scale * p.y};
            };
            const auto transform = [&](glm::vec3 p) { return rotate((p - _center) / _radius); };
            _rotated.clear();
            for (const auto& p : _geometry)
                _rotated.push_back({transform(p.a), transform(p.b), transform(p.c)});
            if (_corners == 3 && _solid)
                std::ranges::sort(_rotated, {}, [](const Primitive& p) { return p.a.z + p.b.z + p.c.z; });
            for (const auto& p : _rotated)
            {
                const auto a = screen(p.a), b = screen(p.b), c = screen(p.c);
                constexpr auto wire = IM_COL32(143, 222, 255, 215);
                if (_corners == 1)
                    canvas->AddCircleFilled(a, 2, wire);
                else if (_corners == 2)
                    canvas->AddLine(a, b, wire, 1.5f);
                else
                {
                    if (_solid)
                    {
                        auto n = glm::cross(p.b - p.a, p.c - p.a);
                        n /= std::max(1e-15f, glm::length(n));
                        const auto light = std::abs(glm::dot(n, glm::vec3(-.4f, .65f, .64f)));
                        const auto fill = IM_COL32(28 + int(55 * light), 71 + int(107 * light), 108 + int(101 * light), 255);
                        if (n.z > 0)
                            canvas->AddTriangleFilled(a, c, b, fill);
                        else
                            canvas->AddTriangleFilled(a, b, c, fill);
                    }
                    if (_wire)
                        canvas->AddTriangle(a, b, c, wire);
                }
            }
            const ImVec2 pivot{origin.x + 46, end.y - 46};
            constexpr ImU32 colors[] = {IM_COL32(255, 120, 115, 255), IM_COL32(111, 238, 155, 255),
                                        IM_COL32(103, 171, 255, 255)};
            for (int i = 0; i < 3; ++i)
            {
                glm::vec3 v{};
                v[i] = 1.f;
                const auto axis = rotate(v);
                const ImVec2 tip{pivot.x + axis.x * 30, pivot.y - axis.y * 30};
                canvas->AddLine(pivot, tip, colors[i], 2.f);
                canvas->AddText(tip, colors[i], i == 0 ? "X" : i == 1 ? "Y" : "Z");
            }
            canvas->PopClipRect();
        }
    };
} // namespace Eugenix::Vulkan::BufferView
