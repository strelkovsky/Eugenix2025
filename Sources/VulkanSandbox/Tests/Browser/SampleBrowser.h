#pragma once

#include "GpuInspector.h"
#include "../LegacySampleApp.h"
#include "Render/Vulkan/ImageData.h"

namespace Eugenix::Vulkan::Browser
{
    class SampleBrowser final : public LegacySampleApp
    {
      public:
        SampleBrowser(Catalog& catalog, std::filesystem::path favorites, bool inspector)
            : _catalog(catalog), _favorites(std::move(favorites))
        {
            _inspector.open = inspector;
            _config.window = {"Eugenix  /  Vulkan Sandbox", 1300, 820};
            _config.debug.showRenderStats = false;
            _config.vulkan.forcedPresentMode = VK_PRESENT_MODE_FIFO_KHR;
        }

        const TestEntry* selection() const { return _selected; }

      private:
        Catalog& _catalog;
        std::filesystem::path _favorites;
        const TestEntry* _selected{};
        GpuInspector _inspector;
        std::optional<Texture> _atlas;
        VkSampler _sampler{};
        VkDescriptorSet _previews{};
        bool _firstFrame = true;

        Result<> prepareSample() override
        {
            EX_TRY(_inspector.initialize(_instance, _physicalDevice, _surface, *_queueFamilyIndices.graphics,
                                         *_queueFamilyIndices.present, _properties2KHR, _catalog));
            auto& style = ImGui::GetStyle();
            style.WindowPadding = {0, 0};
            style.FramePadding = {12, 10};
            style.FrameRounding = style.PopupRounding = 7;
            style.WindowBorderSize = style.PopupBorderSize = 0;
            style.ScrollbarSize = 10;
            style.ItemSpacing = {10, 16};
            style.Colors[ImGuiCol_WindowBg] = {.006f, .009f, .016f, 1};
            style.Colors[ImGuiCol_PopupBg] = {.017f, .024f, .04f, 1};
            style.Colors[ImGuiCol_FrameBg] = {.019f, .026f, .043f, 1};
            style.Colors[ImGuiCol_FrameBgHovered] = {.04f, .055f, .085f, 1};
            style.Colors[ImGuiCol_Button] = style.Colors[ImGuiCol_FrameBg];
            style.Colors[ImGuiCol_TextDisabled] = {.30f, .36f, .46f, 1};
            style.Colors[ImGuiCol_Header] = {.04f, .09f, .15f, 1};
            std::error_code ec;
            if (std::filesystem::is_regular_file(TUTORIAL_FONT, ec))
                ImGui::GetIO().Fonts->AddFontFromFileTTF(TUTORIAL_FONT, 17);

            // Both the CMake and Visual Studio projects define the same source assets directory.
            const auto path = std::filesystem::path(TUTORIAL_ASSETS).parent_path().parent_path() /
                              "VulkanSandbox/Tests/Browser/Previews.jpg";
            auto image = loadRgba(path);
            if (!image || image->width != 8 * 320 || image->height % 180 != 0)
                return {}; // The catalog remains usable without the optional contact sheet.

            const auto format = _swapchain.ImageFormat();
            const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB;
            _atlas.emplace();
            EX_TRY(_atlas->init(_device, _deviceMemoryProperties, {uint32_t(image->width), uint32_t(image->height)},
                                srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM,
                                1, VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core));
            EX_TRY(queueUpload(&*_atlas, image->pixels.get(), image->size()));

            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.magFilter = info.minFilter = VK_FILTER_LINEAR;
            info.addressModeU = info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            EX_TRY(checkResult(vkCreateSampler(_device, &info, nullptr, &_sampler), "Browser sampler"));
            return {};
        }

        void onUiAttached() override
        {
            // ImGui owns the pool. Re-register after each swapchain recreation.
            if (_atlas)
                _previews = ImGui_ImplVulkan_AddTexture(_sampler, _atlas->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        void destroySample() override
        {
            vkDestroySampler(_device, _sampler, nullptr);
            _atlas.reset();
        }

        Result<> recordCommandBuffers(VkCommandBuffer cmd, uint32_t image) override
        {
            VkClearValue clear{};
            VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass = _renderPass;
            pass.framebuffer = _swapChainFramebuffers[image];
            pass.renderArea.extent = _swapchain.Extent();
            pass.clearValueCount = 1;
            pass.pClearValues = &clear;
            vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
            ++_stats.passes;
            _ui.draw(cmd);
            vkCmdEndRenderPass(cmd);
            return {};
        }

        static constexpr auto ink = IM_COL32(232, 241, 255, 255);
        static constexpr auto muted = IM_COL32(82, 100, 133, 255);
        static constexpr auto accent = IM_COL32(32, 176, 247, 255);
        static constexpr auto line = IM_COL32(11, 15, 23, 255);

        static void text(ImVec2 pos, float size, ImU32 color, const char* value)
        {
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), size, pos, color, value);
        }

        static void star(ImVec2 p, bool saved, bool hovered)
        {
            auto* draw = ImGui::GetWindowDrawList();
            ImVec2 points[10];
            for (int i = 0; i < 10; ++i)
            {
                const float a = float(i) * .62831853f;
                const float radius = i % 2 ? 5.f : 10.f;
                points[i] = {p.x + radius * std::sin(a), p.y - radius * std::cos(a)};
            }
            if (saved)
                draw->AddConcavePolyFilled(points, 10, IM_COL32(255, 151, 15, 255));
            else
                draw->AddPolyline(points, 10, hovered ? accent : ink, ImDrawFlags_Closed, 1.5f);
        }

        void sidebar(float width, float height, bool& reset)
        {
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled({0, 0}, {width, height}, IM_COL32(3, 4, 8, 255));
            draw->AddLine({width, 0}, {width, height}, line);
            draw->AddTriangleFilled({21, 28}, {32, 28}, {40, 55}, accent);
            draw->AddTriangleFilled({38, 28}, {56, 28}, {41, 52}, IM_COL32(18, 82, 235, 255));
            text({66, 22}, 22, ink, "Vulkan");
            text({67, 47}, 13, muted, "SANDBOX");
            text({22, 99}, 13, muted, "LIBRARY");
            text({22, 244}, 13, muted, "COLLECTIONS");

            for (int i = 0; i < int(std::size(collections)); ++i)
            {
                const float y = 124.f + 45 * i + (i >= 2 ? 55 : 0);
                ImGui::SetCursorPos({12, y});
                const auto group = Collection(i);
                if (ImGui::InvisibleButton(collections[i], {width - 24, 40}))
                {
                    _catalog.collection = group;
                    reset = true;
                }

                const bool active = _catalog.collection == group;
                if (active || ImGui::IsItemHovered())
                    draw->AddRectFilled({12, y}, {width - 12, y + 40},
                                        active ? IM_COL32(4, 17, 34, 255) : line, 7);
                const auto color = active ? accent : ink;
                if (group == All)
                {
                    for (int j = 0; j < 4; ++j)
                    {
                        const float x = 25.f + (j % 2) * 9;
                        const float top = y + 12 + (j / 2) * 9;
                        draw->AddRectFilled({x, top}, {x + 7, top + 7}, color, 1);
                    }
                }
                else if (group == Favorites)
                    star({33, y + 20}, true, false);
                else
                    draw->AddCircleFilled({33, y + 20}, 4, active ? accent : muted);

                const auto count = group == All ? _catalog.tests.size() : group == Favorites ?
                    _catalog.favorites.size() : size_t(std::ranges::count(_catalog.tests, group, &TestEntry::collection));
                text({54, y + 11}, 17, color, collections[i]);
                text({width - 46, y + 12}, 15, active ? accent : muted, std::to_string(count).c_str());
            }

            const float extra = renderDocReady() ? 21.f : 0.f;
            if (height >= 780 + extra)
            {
                text({22, height - 236 - extra}, 13, muted, "SAMPLE CAMERA");
                text({22, height - 212 - extra}, 15, ink, "Ctrl+F9      Record path");
                text({22, height - 191 - extra}, 15, ink, "Ctrl+F10    Play latest");
            }

            if (height >= 696 + extra)
            {
                text({22, height - 157 - extra}, 13, muted, "CAPTURE");
                if (renderDocReady())
                    text({22, height - 154}, 15, ink, "Ctrl+F8      RenderDoc");
                text({22, height - 133}, 15, ink, "Ctrl+F11    Record video");
                text({22, height - 112}, 15, ink, "Ctrl+F12    Save PNG");
            }

            if (height >= 604)
            {
                const auto& gpu = _inspector.properties();
                draw->AddLine({20, height - 90}, {width - 20, height - 90}, line);
                text({22, height - 70}, 14, accent,
                     std::format("Vulkan {}.{}", VK_API_VERSION_MAJOR(gpu.apiVersion),
                                 VK_API_VERSION_MINOR(gpu.apiVersion)).c_str());
                draw->PushClipRect({20, height - 48}, {width - 12, height}, true);
                text({22, height - 46}, 15, ink, gpu.deviceName);
                draw->PopClipRect();
            }
        }

        void card(const TestEntry& test, float width, float imageHeight)
        {
            const auto p = ImGui::GetCursorScreenPos();
            const ImVec2 end{p.x + width, p.y + imageHeight + 70};
            const ImVec2 starPos{end.x - 26, p.y + 26};
            const bool clicked = ImGui::InvisibleButton(test.key.data(), {width, end.y - p.y});
            if (!ImGui::IsItemVisible())
                return;
            const bool hovered = ImGui::IsItemHovered();
            const auto mouse = ImGui::GetMousePos();
            const bool pin = hovered && std::abs(mouse.x - starPos.x) < 19 && std::abs(mouse.y - starPos.y) < 19;
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (clicked && pin)
            {
                if (!_catalog.toggle(test, _favorites))
                    _catalog.message = "Cannot save favorites. Changes apply to this session only.";
            }
            else if (clicked)
                _selected = &test;

            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(p, end, hovered ? IM_COL32(6, 11, 19, 255) : IM_COL32(4, 6, 11, 255), 10);
            const int slot = previewSlot(test.key);
            if (_previews && slot >= 0 && (slot / 8 + 1) * 180 <= int(_atlas->extent.height))
            {
                const float x = float(slot % 8) * 320, y = float(slot / 8) * 180;
                const auto uv = [&](float u, float v) { return ImVec2{u / 2560, v / _atlas->extent.height}; };
                draw->AddImageRounded(reinterpret_cast<ImTextureID>(_previews), p, {end.x, p.y + imageHeight},
                                      uv(x + .5f, y + .5f), uv(x + 319.5f, y + 179.5f),
                                      IM_COL32_WHITE, 10, ImDrawFlags_RoundCornersTop);
            }
            else
                text({p.x + 18, p.y + imageHeight * .5f}, 19, muted, "Preview unavailable");

            draw->AddRectFilled({p.x + 10, p.y + 10}, {p.x + 59, p.y + 37}, IM_COL32(1, 2, 4, 245), 6);
            text({p.x + 17, p.y + 15}, 16, ink, std::format("#{}", test.key).c_str());
            draw->AddCircleFilled(starPos, 16, IM_COL32(1, 2, 4, 245));
            star(starPos, _catalog.favorite(test), pin);
            const auto& report = _inspector.report(test);
            const auto status = GpuInspector::label(report);
            const float statusWidth = ImGui::CalcTextSize(status).x;
            const auto statusColor = ImGui::ColorConvertFloat4ToU32(GpuInspector::color(report));
            text({end.x - statusWidth - 12, end.y - 30}, 15, statusColor, status);
            draw->PushClipRect({p.x, p.y}, {end.x - 9, end.y}, true);
            text({p.x + 16, end.y - 58}, 19, ink, test.label);
            draw->PopClipRect();
            draw->PushClipRect({p.x, p.y}, {end.x - statusWidth - 19, end.y}, true);
            text({p.x + 16, end.y - 30}, 15, muted,
                 std::format("{}   /   {}", collections[test.collection], topics[int(test.topic)]).c_str());
            draw->PopClipRect();
            draw->AddRect(p, end, hovered ? accent : line, 10, 0, hovered ? 2.f : 1.f);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            {
                if (pin)
                    ImGui::SetTooltip("%s", _catalog.favorite(test) ? "Remove from favorites" : "Add to favorites");
                else
                    GpuInspector::tooltip(report);
            }
        }

        Result<> controls() override
        {
            const auto size = ImGui::GetIO().DisplaySize;
            const bool compact = size.x < 850 || size.y < 530;
            const float sidebarWidth = compact ? 0.f : 232.f;
            const float left = sidebarWidth + 26;
            const float available = std::max(240.f, size.x - left - 26);
            const bool narrow = available < 730;
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize(size);
            ImGui::Begin("##Browser", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                _inspector.open = !_inspector.open;
            if (_inspector.open)
            {
                _inspector.draw(_catalog);
                ImGui::End();
                return {};
            }

            bool reset = false;
            if (!compact)
                sidebar(sidebarWidth, size.y, reset);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12, 10});
            if (compact)
            {
                int group = _catalog.collection;
                ImGui::SetCursorPos({left, 22});
                ImGui::SetNextItemWidth(std::min(available, 215.f));
                if (ImGui::Combo("##Collections", &group, collections, int(std::size(collections))))
                {
                    _catalog.collection = Collection(group);
                    reset = true;
                }
            }
            else
                text({left, 26}, 28, ink, collections[_catalog.collection]);

            const float filters = narrow ? 78.f : 23.f;
            const float topicWidth = std::min(204.f, available * .45f);
            const float searchWidth = std::min(300.f, available - topicWidth - 12);
            ImGui::SetCursorPos({left + available - topicWidth - searchWidth - 12, filters});
            ImGui::SetNextItemWidth(searchWidth);
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_K))
                ImGui::SetKeyboardFocusHere();
            reset |= ImGui::InputTextWithHint("##Search", "Search samples or ID    Ctrl+K",
                                             _catalog.search, sizeof(_catalog.search));
            const bool enter = ImGui::IsItemActive() || ImGui::IsItemDeactivated();
            ImGui::SameLine(0, 12);
            ImGui::SetNextItemWidth(topicWidth);
            reset |= ImGui::Combo("##Topic", &_catalog.topic, topics, int(std::size(topics)));

            const auto items = _catalog.results();
            if (enter && !items.empty() && ImGui::IsKeyPressed(ImGuiKey_Enter, false))
                _selected = items.front();

            const bool small = available < 490;
            const float button = small ? 85.f : 168.f;
            ImGui::SetCursorPos({left + available - button, filters + 44});
            if (ImGui::Button(small ? "GPU  F2" : "GPU Inspector    F2", {button, 30}))
                _inspector.open = true;
            ImGui::SetCursorPos({left, filters + 51});
            if (_catalog.message.empty())
            {
                ImGui::TextDisabled("%zu %s    /    %s", items.size(), items.size() == 1 ? "sample" : "samples",
                                    available < 315 ? "Click to run" :
                                    available < 610 ? "Click to launch" : "Click to launch    /    Hover for GPU requirements");
            }
            else
            {
                if (ImGui::SmallButton("Dismiss"))
                    _catalog.message.clear();
                ImGui::SameLine();
                ImGui::PushClipRect({left, filters + 44}, {left + available - button - 5, filters + 82}, true);
                ImGui::TextColored({1, .52f, .18f, 1}, "%s", _catalog.message.c_str());
                ImGui::PopClipRect();
            }
            ImGui::PopStyleVar();

            ImGui::SetCursorPos({left, filters + 85});
            if (reset)
                ImGui::SetNextWindowScroll({0, 0});
            ImGui::BeginChild("##Cards", {available + 16, 0});
            // On return the new child needs one layout pass to know its scroll range.
            if (_firstFrame && !reset)
                ImGui::SetScrollY(_catalog.scroll);
            _firstFrame = false;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14, 12});
            if (items.empty())
            {
                ImGui::TextDisabled("No samples match this selection.");
                if (ImGui::Button("Show all samples"))
                {
                    _catalog.collection = All;
                    _catalog.topic = 0;
                    _catalog.search[0] = 0;
                }
            }
            const int columns = std::max(1, int((available + 18) / 310));
            const float width = std::floor((available + 18) / columns) - 18;
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (i % columns)
                    ImGui::SameLine(0, 18);
                card(*items[i], width, std::floor(width * 9 / 16));
            }
            _catalog.scroll = ImGui::GetScrollY();
            ImGui::PopStyleVar();
            ImGui::EndChild();
            ImGui::End();
            if (_selected)
                glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Browser
