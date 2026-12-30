#pragma once

#include <bit>
#include <imgui.h>
#include "Compatibility.h"
#include "../VulkanSampleApp.h"
#include "../Runner/SampleOptions.h"

namespace Eugenix::Vulkan::Browser
{
    class GpuInspector
    {
        static constexpr ImVec4 good{.09f, .75f, .45f, 1};
        static constexpr ImVec4 amber{1, .52f, .09f, 1};
        static constexpr ImVec4 red{1, .19f, .17f, 1};
        static constexpr ImVec4 blue{.12f, .65f, .99f, 1};
        static constexpr ImVec4 dim{.33f, .40f, .52f, 1};
        static constexpr ImVec4 colors[] = {good, amber, red, dim};
        static constexpr const char* labels[] = {"Ready", "Fallback", "Missing", "Unknown"};
        static constexpr const char* tabs[] = {"Overview", "Features", "Extensions", "Samples"};

        GpuCapabilities _gpu;
        std::vector<Assessment> _reports;
        std::array<int, 4> _counts{};
        int _tab{}, _filter{};
        char _query[4][96]{};

        static std::string version(uint32_t api)
        {
            return std::format("{}.{}.{}", VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), VK_API_VERSION_PATCH(api));
        }

        static std::string bytes(VkDeviceSize amount)
        {
            return amount >= (1ull << 30) ? std::format("{:.2f} GiB", double(amount) / (1ull << 30)) :
                                            std::format("{:.1f} MiB", double(amount) / (1ull << 20));
        }

        static void metric(const char* label, const std::string& value, ImVec4 color)
        {
            ImGui::TableNextColumn();
            ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(4, 7, 13, 255));
            ImGui::TextColored(dim, "%s", label);
            ImGui::PushFont(nullptr, 25);
            ImGui::TextColored(color, "%s", value.c_str());
            ImGui::PopFont();
        }

        static void row(const char* name, const std::string& value, ImVec4 color = ImVec4(1, 1, 1, 1))
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(dim, "%s", name);
            ImGui::TableNextColumn();
            ImGui::TextColored(color, "%s", value.c_str());
        }

        static void section(const char* title)
        {
            ImGui::TextColored(blue, "%s", title);
            ImGui::Separator();
        }

        void limits() const
        {
            section("DEVICE LIMITS");
            if (ImGui::BeginTable("Limits", 2, ImGuiTableFlags_RowBg))
            {
                const auto& l = _gpu.properties.limits;
                const auto& size = l.maxComputeWorkGroupSize;
                const auto& count = l.maxComputeWorkGroupCount;
                row("2D texture", std::format("{} px", l.maxImageDimension2D));
                row("3D texture", std::format("{} px", l.maxImageDimension3D));
                row("Color attachments", std::to_string(l.maxColorAttachments));
                row("Max color / depth MSAA", std::format("{}x", std::bit_floor(l.framebufferColorSampleCounts &
                                                                                   l.framebufferDepthSampleCounts)));
                row("Sampler anisotropy", std::format("{:.0f}x", l.maxSamplerAnisotropy));
                row("Sampled images per stage", std::to_string(l.maxPerStageDescriptorSampledImages));
                row("Push constants", std::format("{} B", l.maxPushConstantsSize));
                row("Uniform buffer range", std::format("{} KiB", l.maxUniformBufferRange / 1024));
                row("Storage buffer range", bytes(l.maxStorageBufferRange));
                row("Draws per indirect call", std::to_string(l.maxDrawIndirectCount));
                row("Compute workgroup", std::format("{} x {} x {}", size[0], size[1], size[2]));
                row("Invocations per group", std::to_string(l.maxComputeWorkGroupInvocations));
                row("Dispatch groups", std::format("{} x {} x {}", count[0], count[1], count[2]));
                row("Shared memory per group", std::format("{} KiB", l.maxComputeSharedMemorySize / 1024));
                row("Timestamp period", std::format("{:.3f} ns", l.timestampPeriod));
                ImGui::EndTable();
            }
        }

        void hardware() const
        {
            const auto& p = _gpu.properties;
            section("ADAPTER");
            if (ImGui::BeginTable("Adapter", 2, ImGuiTableFlags_RowBg))
            {
                row("Vulkan loader", version(_gpu.loader));
                row("Device API", version(p.apiVersion));
                row("Vendor / device ID", std::format("{:04X} / {:04X}", p.vendorID, p.deviceID));
                row("Device extensions", std::to_string(_gpu.extensions.size()));
                row("Memory types", std::to_string(_gpu.memory.memoryTypeCount));
                ImGui::EndTable();
            }

            section("MEMORY HEAPS");
            if (ImGui::BeginTable("Heaps", 2, ImGuiTableFlags_RowBg))
            {
                for (uint32_t i = 0; i < _gpu.memory.memoryHeapCount; ++i)
                {
                    const auto& heap = _gpu.memory.memoryHeaps[i];
                    const char* kind = heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? "Device local" : "Non-local";
                    row(std::format("#{}   {}", i, kind).c_str(), bytes(heap.size));
                }
                ImGui::EndTable();
            }

            section("QUEUE FAMILIES");
            if (ImGui::BeginTable("Queues", 2, ImGuiTableFlags_RowBg))
            {
                for (size_t i = 0; i < _gpu.queues.size(); ++i)
                {
                    const auto& q = _gpu.queues[i];
                    const auto label = std::format("#{}   {} queue{}{}{}", i, q.queueCount, q.queueCount == 1 ? "" : "s",
                                                   i == _gpu.graphics ? "   GFX" : "", i == _gpu.present ? "   Present" : "");
                    std::string types;
                    if (q.queueFlags & VK_QUEUE_GRAPHICS_BIT) types += "Graphics  ";
                    if (q.queueFlags & VK_QUEUE_COMPUTE_BIT) types += "Compute  ";
                    if (q.queueFlags & VK_QUEUE_TRANSFER_BIT) types += "Transfer  ";
                    if (q.queueFlags & VK_QUEUE_VIDEO_DECODE_BIT_KHR) types += "Decode  ";
                    if (q.queueFlags & VK_QUEUE_VIDEO_ENCODE_BIT_KHR) types += "Encode  ";
                    row(label.c_str(), types.empty() ? std::format("Flags 0x{:x}", q.queueFlags) : types);
                }
                ImGui::EndTable();
            }
        }

        void overview()
        {
            if (ImGui::BeginTable("Summary", ImGui::GetContentRegionAvail().x > 660 ? 4 : 2))
            {
                VkDeviceSize local{};
                for (uint32_t i = 0; i < _gpu.memory.memoryHeapCount; ++i)
                    if (_gpu.memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                        local += _gpu.memory.memoryHeaps[i].size;
                metric("Device-local capacity", bytes(local), blue);
                metric("Samples ready", std::format("{} / {}", _counts[0], _reports.size()), good);
                metric("Samples with fallback", std::to_string(_counts[1]), amber);
                metric("Missing / unknown", std::format("{} / {}", _counts[2], _counts[3]), _counts[2] ? red : dim);
                ImGui::EndTable();
            }
            ImGui::Spacing();
            if (ImGui::BeginTable("Overview", ImGui::GetContentRegionAvail().x > 960 ? 2 : 1))
            {
                ImGui::TableNextColumn();
                hardware();
                ImGui::TableNextColumn();
                limits();
                ImGui::EndTable();
            }
        }

        void features(const std::string& query) const
        {
            if (!ImGui::BeginTable("Features", 2, ImGuiTableFlags_RowBg))
                return;
            int matches = 0;
            auto show = [&](const char* name, bool enabled, bool extended = true)
            {
                if (!lower(name).contains(query))
                    return;
                ++matches;
                if (extended && !_gpu.extended)
                    row(name, "Unknown", dim);
                else
                    row(name, enabled ? "Supported" : "Unavailable", enabled ? good : amber);
            };
            const auto& g = _gpu;
            show("Graphics queue supports compute", g.compute(), false);
            show("Geometry shader", g.core.geometryShader, false);
            show("Tessellation shader", g.core.tessellationShader, false);
            show("Multi-draw indirect", g.core.multiDrawIndirect, false);
            show("Shader draw parameters", g.drawParameters);
            show("Demote to helper invocation", g.demote);
            show("Non-solid fill", g.core.fillModeNonSolid, false);
            show("Wide lines", g.core.wideLines, false);
            show("Large points", g.core.largePoints, false);
            show("Depth clamp", g.core.depthClamp, false);
            show("Independent blending", g.core.independentBlend, false);
            show("Fragment stores and atomics", g.core.fragmentStoresAndAtomics, false);
            show("BC texture compression", g.core.textureCompressionBC, false);
            show("Sampler anisotropy", g.core.samplerAnisotropy, false);
            show("Dynamic rendering", g.dynamicRendering);
            show("Synchronization 2", g.sync2);
            show("Timeline semaphores", g.timeline);
            show("Indirect draw count", g.indirectCount);
            show("Descriptor indexing / non-uniform sampled images", g.nonUniformImages);
            show("Descriptor heap with maintenance 5", g.descriptorHeap);
            show("Buffer device address", g.address);
            show("Mesh shader", g.mesh);
            show("Task shader with vertex stores", g.task);
            show("Mesh shader queries", g.meshQueries);
            show("8-bit and 16-bit storage buffers", g.narrowStorage);
            show("Ray queries with acceleration structures", g.rayQuery);
            show("Opacity micromaps for ray queries", g.micromap);
            show("Cluster acceleration structures for ray queries", g.clusters);
            show("Shader FP16", g.fp16);
            show("Vulkan memory model", g.memoryModel);
            show("Vulkan memory model device scope", g.deviceScope);
            show("Cooperative Vector", g.cooperative);
            show("Cooperative Vector FP16 x16 / compute", g.vectorProduct(16, VK_SHADER_STAGE_COMPUTE_BIT, false));
            show("Cooperative Vector FP16 x16 / fragment + device scope", g.vectorProduct(16, VK_SHADER_STAGE_FRAGMENT_BIT, true));
            show("Device fault diagnostics", g.deviceFault);
            show("Memory budget", g.has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME), false);
            show("Pipeline creation feedback", g.properties.apiVersion >= VK_API_VERSION_1_3 ||
                                               g.has(VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME), false);
            ImGui::EndTable();
            if (!matches)
                ImGui::TextDisabled("No matching features.");
        }

        void extensions(const std::string& query) const
        {
            if (!ImGui::BeginTable("Extensions", 2, ImGuiTableFlags_RowBg))
                return;
            ImGui::TableSetupColumn("Device extension", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Revision", ImGuiTableColumnFlags_WidthFixed, 110);
            ImGui::TableHeadersRow();
            int matches = 0;
            for (const auto& ext : _gpu.extensions)
                if (lower(ext.extensionName).contains(query))
                {
                    ++matches;
                    row(ext.extensionName, std::to_string(ext.specVersion), dim);
                }
            ImGui::EndTable();
            if (!matches)
                ImGui::TextDisabled("No matching device extensions.");
        }

        void samples(const Catalog& catalog, const std::string& query) const
        {
            int matches = 0;
            for (size_t i = 0; i < _reports.size(); ++i)
            {
                const auto& report = _reports[i];
                const auto& test = *report.sample;
                if ((_filter && _filter != int(report.status) + 1) ||
                    (!catalog.keywords[i].contains(query) && test.key != query))
                    continue;

                ++matches;
                ImGui::PushID(test.key.data());
                ImGui::TextColored(color(report), "%s", label(report));
                ImGui::SameLine(105);
                const auto title = std::format("#{}   {}", test.key, test.title);
                if (ImGui::TreeNodeEx("##Sample", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", title.c_str()))
                {
                    checklist(report);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (!matches)
                ImGui::TextDisabled("No matching samples.");
        }

        static void checklist(const Assessment& report)
        {
            for (const auto& item : report.checks)
            {
                const auto status = !item.known ? Compatibility::Unknown : item.supported ? Compatibility::Ready :
                                    item.required ? Compatibility::Missing : Compatibility::Fallback;
                ImGui::TextColored(colors[int(status)], "%s", !item.known ? "?" : item.supported ? "Yes" : "No");
                ImGui::SameLine(68);
                ImGui::TextDisabled("%s", item.required ? "Required" : "Optional");
                ImGui::SameLine(161);
                ImGui::TextUnformatted(item.name.c_str());
            }
        }

      public:
        bool open{};

        Result<> initialize(VkInstance instance, VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t graphics,
                            uint32_t present, bool khr, const Catalog& catalog)
        {
            EX_TRY(_gpu.query(instance, gpu, surface, graphics, present, khr));
            _reports.reserve(catalog.tests.size());
            for (const auto& test : catalog.tests)
            {
                // Constructors set up VulkanConfig only. They never call Run() or create another device.
                const auto& report = _reports.emplace_back(assess(test, test.make(test.title, 0, {})->requestedVulkan(), _gpu));
                ++_counts[int(report.status)];
            }
            std::printf("GPU inspector | %zu extensions | %zu samples | ready %d | fallback %d | missing %d | unknown %d\n",
                        _gpu.extensions.size(), _reports.size(), _counts[0], _counts[1], _counts[2], _counts[3]);
            return {};
        }

        const VkPhysicalDeviceProperties& properties() const { return _gpu.properties; }
        const Assessment& report(const TestEntry& test) const { return _reports[&test - _reports.front().sample]; }
        static const char* label(const Assessment& report) { return labels[int(report.status)]; }
        static ImVec4 color(const Assessment& report) { return colors[int(report.status)]; }

        static void tooltip(const Assessment& report)
        {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(report.sample->title);
            ImGui::TextColored(color(report), "%s on the browser GPU", label(report));
            ImGui::Separator();
            checklist(report);
            ImGui::EndTooltip();
        }

        void draw(const Catalog& catalog)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10, 9});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 20});
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {9, 5});
            ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, IM_COL32(4, 6, 11, 255));
            ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, IM_COL32(5, 10, 17, 255));
            ImGui::PushStyleColor(ImGuiCol_Separator, IM_COL32(13, 19, 30, 255));
            ImGui::BeginChild("##Inspector", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
            if (ImGui::Button("<   Catalog     F2"))
                open = false;
            if (ImGui::GetWindowWidth() > 435)
                ImGui::SameLine(200);
            ImGui::PushFont(nullptr, 25);
            ImGui::TextUnformatted("GPU Inspector");
            ImGui::PopFont();
            ImGui::Spacing();
            ImGui::PushFont(nullptr, 27);
            ImGui::TextColored(blue, "%s", _gpu.properties.deviceName);
            ImGui::PopFont();
            const auto driver = _gpu.driver.empty() ? std::format("Driver 0x{:08X}", _gpu.properties.driverVersion) : _gpu.driver;
            ImGui::TextDisabled("Vulkan %s    /    %s", version(_gpu.properties.apiVersion).c_str(), driver.c_str());

            const auto width = ImGui::GetContentRegionAvail().x;
            for (int i = 0; i < 4; ++i)
            {
                if (i && (width > 510 || i % 2))
                    ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, i == _tab ? ImVec4(.018f, .096f, .19f, 1) :
                                                               ImGui::GetStyleColorVec4(ImGuiCol_Button));
                if (ImGui::Button(tabs[i], {116, 36}))
                    _tab = i;
                ImGui::PopStyleColor();
            }
            ImGui::Separator();
            if (_tab)
            {
                ImGui::SetNextItemWidth(std::min(340.f, width));
                ImGui::PushID(_tab);
                ImGui::InputTextWithHint("##Filter", _tab == 3 ? "Filter by name or ID" : "Filter by name",
                                         _query[_tab], sizeof(_query[_tab]));
                ImGui::PopID();
                if (_tab == 3)
                {
                    if (width > 570) ImGui::SameLine();
                    ImGui::SetNextItemWidth(200);
                    ImGui::Combo("##Status", &_filter, "All statuses\0Ready\0Fallback\0Missing\0Unknown\0");
                    ImGui::TextWrapped("Preflight on this adapter. Expand a sample to see its requested features. "
                                       "Fallback indicates missing optional features. Startup may choose another adapter.");
                }
            }
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
            ImGui::PushID(_tab);
            ImGui::BeginChild("##TabBody", {0, 0});
            const auto query = lower(_query[_tab]);
            switch (_tab)
            {
                case 0: overview(); break;
                case 1: features(query); break;
                case 2: extensions(query); break;
                case 3: samples(catalog, query); break;
            }
            ImGui::EndChild();
            ImGui::PopID();
            ImGui::PopStyleVar();
            ImGui::EndChild();
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(3);
        }
    };
} // namespace Eugenix::Vulkan::Browser
