#pragma once

#include <imgui.h>
#include <vulkan/vk_enum_string_helper.h>
#include <algorithm>
#include <string_view>
#include "Render/Vulkan/PipelineCache.h"

namespace Eugenix::Vulkan
{
    class PipelineInspector
    {
        using Record = Pipelines::Record;
        static constexpr ImVec4 graphics{.36f, .77f, 1.f, 1.f};
        static constexpr ImVec4 compute{.44f, .92f, .71f, 1.f};

      public:
        bool open{};

        void select(uint64_t id)
        {
            _selected = id;
            _type = 0;
            _bound = false;
            _filter.Clear();
            _focus = open = true;
        }

        void draw(const PipelineCache& cache)
        {
            if (!open)
                return;
            std::vector<const Record*> rows;
            unsigned gfx{}, cs{}, active{}, binds{};
            for (const auto& [handle, p] : cache.catalog.live())
            {
                p.compute ? ++cs : ++gfx;
                active += p.last != 0;
                binds += p.last;
                if ((_type == 1 && p.compute) || (_type == 2 && !p.compute) || (_bound && !p.last))
                    continue;
                if (!_filter.IsActive() || std::ranges::any_of(p.stages, [&](const auto& s)
                    { return _filter.PassFilter(s.name.c_str()); }))
                    rows.push_back(&p);
            }
            std::ranges::sort(rows, {}, &Record::id);
            if (_sortTime)
                std::ranges::stable_sort(rows, std::greater{}, &Record::cpuMs);
            if (binds && _logged != cache.catalog.revision())
            {
                _logged = cache.catalog.revision();
                std::printf("GPU pipelines: graphics=%u compute=%u active=%u binds=%u\n", gfx, cs, active, binds);
                for (const auto& [handle, p] : cache.catalog.live())
                    std::printf("  Pipeline #%llu %s %s stages=%zu binds=%u bindings=%zu mappings=%zu feedback=%s\n",
                                p.id, p.compute ? "CS" : "GFX", label(p), p.stages.size(), p.last,
                                p.layout.bindings.size(), p.mappings.size(), feedback(p));
                std::fflush(stdout);
            }

            if (_focus)
                ImGui::SetNextWindowFocus();
            const auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(1120.f, size.x - 24), std::min(720.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1));
            if (ImGui::Begin("GPU Pipeline Inspector    [Ctrl+P]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                ImGui::TextColored(graphics, "GRAPHICS  %u", gfx);
                ImGui::SameLine();
                ImGui::TextColored(compute, "   COMPUTE  %u", cs);
                ImGui::SameLine();
                ImGui::Text("   Last submission   %u active   %u binds", active, binds);
                ImGui::SameLine();
                ImGui::TextDisabled("   Cache %s   /   Feedback %s", cache.mode(), cache.feedback() ? "on" : "off");
                const auto& g = cache.stats().graphics;
                const auto& c = cache.stats().compute;
                ImGui::Text("Lifetime   %u creates    CPU %.3f ms", g.count + c.count, g.cpuMs + c.cpuMs);
                ImGui::SameLine();
                if (g.valid + c.valid)
                    ImGui::Text("   Driver %.3f ms    Cache hits %u / %u valid", g.driverMs + c.driverMs,
                                g.hits + c.hits, g.valid + c.valid);
                else
                    ImGui::TextDisabled("   Driver timing and cache hits unavailable");
                ImGui::Separator();
                ImGui::BeginChild("Pipeline catalog", {std::min(376.f, ImGui::GetContentRegionAvail().x * .35f), 0},
                                  ImGuiChildFlags_Borders);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::InputTextWithHint("##Filter", "Filter shader names...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                    _filter.Build();
                ImGui::SetNextItemWidth(108);
                ImGui::Combo("##Kind", &_type, "All\0Graphics\0Compute\0");
                ImGui::SameLine();
                ImGui::Checkbox("Bound last frame", &_bound);
                ImGui::Checkbox("Slowest creation first", &_sortTime);
                ImGui::SeparatorText("ID / type / shader");
                ImGui::BeginChild("List");
                if (!rows.empty() && !std::ranges::contains(rows, _selected, &Record::id))
                    _selected = rows.front()->id;
                const Record* selected{};
                for (const auto* p : rows)
                {
                    ImGui::PushID(int(p->id));
                    ImGui::TextColored(p->compute ? compute : graphics, "%3llu %s", p->id, p->compute ? " CS" : "GFX");
                    ImGui::SameLine();
                    if (ImGui::Selectable(label(*p), _selected == p->id))
                        _selected = p->id;
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::BeginTooltip();
                        ImGui::Text("#%llu   %u binds last frame   %llu total", p->id, p->last, p->binds);
                        ImGui::Text("CPU %.3f ms    Cache %s", p->cpuMs, feedback(*p));
                        for (const auto& s : p->stages)
                            ImGui::TextUnformatted(s.name.c_str());
                        ImGui::EndTooltip();
                    }
                    ImGui::PopID();
                    if (_selected == p->id)
                    {
                        selected = p;
                        if (_focus)
                        {
                            ImGui::SetScrollHereY();
                            _focus = false;
                            std::printf("GPU pipeline selected: #%llu %s\n", p->id, label(*p));
                            std::fflush(stdout);
                        }
                    }
                }
                ImGui::EndChild();
                ImGui::EndChild();
                ImGui::SameLine();
                ImGui::BeginChild("Selected pipeline", {}, ImGuiChildFlags_Borders);
                if (selected)
                    details(*selected);
                else
                    ImGui::TextDisabled(gfx + cs ? "No matching pipelines" : "Waiting for pipeline creation...");
                ImGui::EndChild();
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        ImGuiTextFilter _filter;
        uint64_t _selected{}, _logged{};
        int _type{};
        bool _bound{}, _sortTime{}, _focus{};

        static const char* label(const Record& p)
        {
            return p.stages.empty() ? "(no shaders)" : p.stages.back().name.c_str();
        }

        static const char* feedback(const Record& p)
        {
            return !p.valid ? "unavailable" : p.hit ? "hit" : "no hit";
        }

        static const char* shortName(const char* name, std::string_view prefix)
        {
            return std::string_view(name).starts_with(prefix) ? name + prefix.size() : name;
        }

        static const char* format(VkFormat value)
        {
            return shortName(string_VkFormat(value), "VK_FORMAT_");
        }

        static const char* compare(VkCompareOp op)
        {
            return shortName(string_VkCompareOp(op), "VK_COMPARE_OP_");
        }

        static const char* on(bool value) { return value ? "on" : "off"; }

        static void details(const Record& p)
        {
            ImGui::TextColored(p.compute ? compute : graphics, "%s  #%llu", p.compute ? "COMPUTE" : "GRAPHICS", p.id);
            ImGui::SameLine();
            ImGui::Text("   %u binds last frame    %llu total", p.last, p.binds);
            ImGui::Text("Creation    CPU %.3f ms", p.cpuMs);
            ImGui::SameLine();
            if (p.valid)
                ImGui::Text("   Driver %.3f ms    Application cache %s", p.driverMs, feedback(p));
            else
                ImGui::TextDisabled("   Driver feedback unavailable");

            ImGui::SeparatorText("Shader stages");
            for (const auto& s : p.stages)
            {
                const std::string_view type = shortName(string_VkShaderStageFlagBits(s.type), "VK_SHADER_STAGE_");
                const auto stage = type.substr(0, type.find("_BIT"));
                ImGui::TextColored(p.compute ? compute : graphics, "%.*s", int(stage.size()), stage.data());
                ImGui::SameLine(180);
                ImGui::TextWrapped("%s   /   %s", s.name.c_str(), s.entry.c_str());
                const auto& shader = s.reflection;
                if (shader.codeBytes && ImGui::TreeNode(&s, "SPIR-V   %zu bytes   %zu bindings",
                                                        shader.codeBytes, shader.resources.size()))
                {
                    for (const auto& b : shader.resources)
                        ImGui::Text("Set %u binding %u   %s [%s]   %s", b.set, b.binding,
                                    shortName(string_VkDescriptorType(b.type), "VK_DESCRIPTOR_TYPE_"),
                                    b.count ? std::to_string(b.count).c_str() : "runtime", b.name.c_str());
                    if (shader.pushBytes)
                        ImGui::Text("Push constants   offset %u   %u bytes", shader.pushOffset, shader.pushBytes);
                    for (const auto& input : shader.inputs)
                        ImGui::Text("Input  %u   %s", input.location, format(input.format));
                    for (const auto& output : shader.outputs)
                        ImGui::Text("Output %u   %s", output.location, format(output.format));
                    ImGui::TreePop();
                }
                for (const auto& [id, value] : s.constants)
                    ImGui::TextDisabled("    Specialization ID %u = %u", id, value);
            }
            if (!ImGui::BeginTabBar("Details"))
                return;
            if (!p.compute && ImGui::BeginTabItem("Graphics state"))
            {
                graphicsState(p);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Descriptors"))
            {
                descriptors(p);
                ImGui::EndTabItem();
            }
            if (!p.compute && ImGui::BeginTabItem("Vertex input"))
            {
                for (const auto& stream : p.state.streams)
                    ImGui::Text("Binding %u    Stride %u bytes    %s", stream.binding, stream.stride,
                                stream.inputRate == VK_VERTEX_INPUT_RATE_VERTEX ? "Per vertex" : "Per instance");
                if (p.state.attributes.empty())
                    ImGui::TextDisabled("No fixed vertex attributes");
                for (const auto& a : p.state.attributes)
                    ImGui::Text("Location %u    Binding %u    Offset %u    %s", a.location, a.binding, a.offset, format(a.format));
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        static void stencil(const char* face, const VkStencilOpState& s)
        {
            const auto op = [](auto value) { return shortName(string_VkStencilOp(value), "VK_STENCIL_OP_"); };
            ImGui::Text("%s   %s   Ref %u   Read 0x%x   Write 0x%x", face, compare(s.compareOp),
                        s.reference, s.compareMask, s.writeMask);
            ImGui::TextWrapped("Fail %s   Pass %s   Depth fail %s", op(s.failOp), op(s.passOp), op(s.depthFailOp));
        }

        static void graphicsState(const Record& p)
        {
            const auto& s = p.state;
            const auto& r = s.raster;
            const auto& d = s.depth;
            ImGui::SeparatorText("Rasterization");
            if (std::ranges::contains(p.stages, VK_SHADER_STAGE_MESH_BIT_EXT, &Pipelines::Stage::type))
                ImGui::TextUnformatted("Mesh shader");
            else
                ImGui::TextUnformatted(shortName(string_VkPrimitiveTopology(s.topology), "VK_PRIMITIVE_TOPOLOGY_"));
            ImGui::SameLine();
            ImGui::Text("   %s    MSAA %ux    Line %.1f", shortName(string_VkPolygonMode(r.polygonMode), "VK_POLYGON_MODE_"),
                        unsigned(s.samples), r.lineWidth);
            if (s.topology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST)
                ImGui::Text("Patch control points %u", s.patchSize);
            ImGui::Text("Cull %s    Front %s    Discard %s",
                        r.cullMode ? string_VkCullModeFlags(r.cullMode).c_str() : "NONE",
                        r.frontFace == VK_FRONT_FACE_CLOCKWISE ? "CW" : "CCW", on(r.rasterizerDiscardEnable));
            ImGui::Text("Depth clamp %s    Bias %s", on(r.depthClampEnable), on(r.depthBiasEnable));
            if (r.depthBiasEnable)
            {
                ImGui::SameLine();
                ImGui::Text("   Constant %.2f   Slope %.2f", r.depthBiasConstantFactor, r.depthBiasSlopeFactor);
            }
            for (const auto value : s.dynamic)
            {
                ImGui::TextDisabled("Dynamic %s", shortName(string_VkDynamicState(value), "VK_DYNAMIC_STATE_"));
                ImGui::SameLine();
            }
            if (!s.dynamic.empty())
                ImGui::NewLine();
            ImGui::SeparatorText("Depth / stencil");
            ImGui::Text("Test %s    Write %s    Compare %s    Stencil %s", on(d.depthTestEnable), on(d.depthWriteEnable),
                        compare(d.depthCompareOp), on(d.stencilTestEnable));
            if (!s.renderPass)
                ImGui::Text("Depth %s    Stencil %s", format(s.depthFormat), format(s.stencilFormat));
            if (d.stencilTestEnable)
            {
                stencil("Front", d.front);
                stencil("Back", d.back);
            }
            ImGui::SeparatorText("Attachments / blending");
            if (s.renderPass)
                ImGui::Text("Render pass    Subpass %u", s.subpass);
            else
                ImGui::Text("Dynamic rendering    Color targets %zu", s.colors.size());
            for (size_t i = 0; i < s.blend.size(); ++i)
            {
                const auto& b = s.blend[i];
                const auto mask = b.colorWriteMask;
                ImGui::Text("[%zu]  %-24s   %c%c%c%c   Blend %s", i, i < s.colors.size() ? format(s.colors[i]) : "Render pass",
                            mask & 1 ? 'R' : '-', mask & 2 ? 'G' : '-', mask & 4 ? 'B' : '-', mask & 8 ? 'A' : '-', on(b.blendEnable));
                if (b.blendEnable)
                {
                    const auto factor = [](auto v) { return shortName(string_VkBlendFactor(v), "VK_BLEND_FACTOR_"); };
                    ImGui::TextWrapped("RGB   %s   %s / %s", shortName(string_VkBlendOp(b.colorBlendOp), "VK_BLEND_OP_"),
                                       factor(b.srcColorBlendFactor), factor(b.dstColorBlendFactor));
                    ImGui::TextWrapped("Alpha %s   %s / %s", shortName(string_VkBlendOp(b.alphaBlendOp), "VK_BLEND_OP_"),
                                       factor(b.srcAlphaBlendFactor), factor(b.dstAlphaBlendFactor));
                }
            }
        }

        static void descriptors(const Record& p)
        {
            if (!p.mappings.empty())
            {
                ImGui::SeparatorText("Descriptor heap mappings / bytes");
                for (const auto& b : p.mappings)
                {
                    ImGui::Text("Set %u   Binding %2u   Offset %7u   Array stride %u", b.set, b.slot, b.offset, b.stride);
                    ImGui::SameLine();
                    if (b.indexed)
                        ImGui::Text("Push index @%u", b.pushOffset);
                    else
                        ImGui::TextDisabled("Constant");
                }
                return;
            }
            const auto& push = p.layout.push;
            if (push.size)
                ImGui::Text("Push constants   %u bytes   Offset %u   Stages %s", push.size, push.offset,
                            push.stageFlags == VK_SHADER_STAGE_ALL ? "ALL" : string_VkShaderStageFlags(push.stageFlags).c_str());
            else
                ImGui::TextDisabled("No push constants");
            ImGui::SeparatorText("Declared descriptor bindings");
            if (p.layout.bindings.empty())
                ImGui::TextDisabled("Empty pipeline layout");
            for (const auto& b : p.layout.bindings)
                ImGui::Text("Set %u   Binding %2u   %-26s x%-5u %s", b.set, b.slot,
                            shortName(string_VkDescriptorType(b.type), "VK_DESCRIPTOR_TYPE_"), b.count,
                            b.stages == VK_SHADER_STAGE_ALL ? "ALL" : string_VkShaderStageFlags(b.stages).c_str());
        }
    };
} // namespace Eugenix::Vulkan
