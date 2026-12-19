#pragma once

#include "Measurement.h"
#include "Render/Vulkan/DeviceMemory.h"
#include <imgui.h>
#include <GLFW/glfw3.h>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct VideoMemory
    {
        DeviceLocalMemory local;
        VkDeviceSize maps{}, geometry{}, lighting{}, targets{}, gbuffer{};

        static double mib(VkDeviceSize bytes)
        {
            return double(bytes) / (1024 * 1024);
        }

        VkDeviceSize total() const
        {
            return maps + geometry + lighting + targets;
        }

        void print() const
        {
            std::printf("Bistro VRAM (MiB) | local %.1f", mib(local.capacity));
            if (local.budget)
                std::printf(" | process %.1f | budget %.1f", mib(local.usage), mib(local.budget));
            else
                std::printf(" | process and budget N/A");
            std::printf(" | resources %.1f | textures %.1f | geometry %.1f | lighting %.1f | targets %.1f\n",
                        mib(total()), mib(maps), mib(geometry), mib(lighting), mib(targets));
            std::fflush(stdout);
        }

        void draw() const
        {
            ImGui::Separator();
            ImGui::Text("VRAM  /  device local       %.0f MiB", mib(local.capacity));
            if (local.budget)
            {
                const auto ratio = float(double(local.usage) / double(local.budget));
                ImGui::Text("Process %.0f / %.0f MiB budget   %.1f%%", mib(local.usage), mib(local.budget),
                            ratio * 100);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                      ratio >= .9f ? ImVec4(1, .51f, .28f, 1) : ImVec4(.2f, .76f, .63f, 1));
                ImGui::ProgressBar(std::min(ratio, 1.f), ImVec2(-1, 5), "");
                ImGui::PopStyleColor();
            }
            else
                ImGui::TextDisabled("Process / budget N/A (no memory budget)");

            ImGui::Text("Bistro resources       %.1f MiB", mib(total()));
            ImGui::Text("Textures %.1f   Geometry %.1f MiB", mib(maps), mib(geometry));
            ImGui::Text("Lighting %.1f   Targets  %.1f MiB", mib(lighting), mib(targets));
            if (gbuffer)
                ImGui::Text("  G-Buffer %.1f MiB (included in targets)", mib(gbuffer));
        }
    };

    // Two independent queries per frame slot. A single-pass draw uses only the first.
    struct MeshPrimitiveQueries
    {
        VkQueryPool pool{};
        bool enabled{};

        void init(VkDevice device, uint32_t frames)
        {
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = VK_QUERY_TYPE_MESH_PRIMITIVES_GENERATED_EXT;
            info.queryCount = frames * 2;
            VkQueryPool handle{};
            const auto result = vkCreateQueryPool(device, &info, nullptr, &handle);
            if (result == VK_SUCCESS)
                pool = handle;
            else
                std::printf("Bistro mesh queries unavailable | vkCreateQueryPool (%d)\n", int(result));
        }

        void destroy(VkDevice device)
        {
            vkDestroyQueryPool(device, pool, nullptr);
            pool = {};
        }

        uint32_t reset(VkCommandBuffer cmd, uint32_t frame, bool temporal) const
        {
            if (!pool || !enabled)
                return 0;
            const uint32_t count = temporal ? 2 : 1;
            vkCmdResetQueryPool(cmd, pool, frame * 2, count);
            return count;
        }

        // onFrameComplete has already waited on this slot's fence. Never wait on the next frame.
        void read(VkDevice device, uint32_t frame, uint32_t count, Visibility& camera) const
        {
            std::array<uint64_t, 2> values{};
            const auto result = vkGetQueryPoolResults(device, pool, frame * 2, count, sizeof(values),
                                                      values.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
            if (result == VK_SUCCESS)
                camera.generated = values;
            else
                std::printf("Bistro mesh query read failed (%d)\n", int(result));
        }
    };

    class GpuProfiler
    {
      public:
        VideoMemory memory;

        void reset()
        {
            _current = _live = {};
            _nextUpdate = 0.;
            _showLive = false;
        }

        void sample(std::span<const double> intervals, size_t expected, PassLayout profile)
        {
            // The startup counts of forward and deferred can also occur in steady-state ray modes.
            if (intervals.size() == expected + PassTimings::startupCount)
            {
                // Initial uploads, the sun shadow and all probe faces are recorded only once.
                _startup = std::array<double, PassTimings::startupCount>{};
                std::copy_n(intervals.begin(), _startup->size(), _startup->begin());
                std::printf("Bistro GPU startup | upload %.3f ms | shadow %.3f ms | probe %.3f ms\n",
                            (*_startup)[0], (*_startup)[1], (*_startup)[2]);
                return;
            }

            if (intervals.size() != expected)
                return;
            if (_current.frames && _current.layout != profile)
                _current = {};
            _current.add(intervals, profile);
            const auto now = glfwGetTime();
            if (now >= _nextUpdate)
            {
                _live = _current;
                _current = {};
                _nextUpdate = now + .25;
            }
        }

        void draw(const Measurement& run)
        {
            ImGui::Separator();
            ImGui::TextUnformatted("GPU profiler");
            if (run.finished)
            {
                ImGui::SameLine();
                ImGui::Checkbox("Live", &_showLive);
            }
            const auto& timings = run.finished && !_showLive ? run.passes : _live;
            if (timings.frames)
            {
                if (timings.layout.cull.enabled)
                    drawCulling(timings);
                if (timings.layout.profileShadows)
                    drawShadows(timings, run, run.finished && !_showLive);
                else if (timings.layout.mode < PassMode::Ray)
                    ImGui::TextDisabled("Shadow filtering included in lighting");
                const double sum = timings.total();
                ImGui::Text("Mean %.3f ms   /   %u frames", sum / timings.frames, timings.frames);
                if (ImGui::BeginTable("Pass timings", 4, ImGuiTableFlags_SizingFixedFit))
                {
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(.91f, .65f, .29f, 1));
                    for (size_t i = 0; i < timings.names.size(); ++i)
                    {
                        if (!timings.active(i))
                            continue;
                        const auto fraction = sum > 0 ? float(timings.sums[i] / sum) : 0.f;
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(timings.label(i, timings.layout.cull.temporal, run.shading));
                        ImGui::TableNextColumn();
                        ImGui::Text("%.3f ms", timings.average(i));
                        ImGui::TableNextColumn();
                        ImGui::ProgressBar(fraction, ImVec2(64, 7), "");
                        ImGui::TableNextColumn();
                        ImGui::Text("%.1f%%", fraction * 100);
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndTable();
                }
            }
            else
                ImGui::TextDisabled("GPU timestamps N/A");
            if (_startup && ImGui::TreeNode("First frame only"))
            {
                ImGui::Text("Upload %.2f   Shadow %.2f   Probe %.2f ms", (*_startup)[0], (*_startup)[1],
                            (*_startup)[2]);
                ImGui::TreePop();
            }
            memory.draw();
        }

      private:
        static void drawShadows(const PassTimings& timings, const Measurement& run, bool measured)
        {
            ImGui::Text("GPU shadows   %.4f ms   (%.1f%% GPU)", timings.shadowTotal() / timings.frames,
                        timings.shadowPercent());
            if (measured)
                ImGui::Text("P95 %.4f ms   P99 %.4f ms", run.shadowPercentile(95), run.shadowPercentile(99));
            if (!ImGui::BeginTable("Shadow timings", 3, ImGuiTableFlags_SizingFixedFit))
                return;
            const double total = timings.shadowTotal() / timings.frames;
            timings.shadowStages([total](const char* name, double ms)
            {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::Text("%.4f ms", ms);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f%%", total > 0. ? 100. * ms / total : 0.);
            });
            ImGui::EndTable();
        }

        static void drawCulling(const PassTimings& timings)
        {
            ImGui::TextUnformatted("GPU culling (ms, included in geometry passes)");
            if (!ImGui::BeginTable("Culling timings", 4, ImGuiTableFlags_SizingFixedFit))
                return;
            ImGui::TableSetupColumn("Stream");
            ImGui::TableSetupColumn("Cull");
            ImGui::TableSetupColumn("Gather");
            ImGui::TableSetupColumn("Draw");
            ImGui::TableHeadersRow();
            timings.streams([](const char* name, StreamTimings times, bool gathered)
            {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::Text("%.4f", times.cull);
                ImGui::TableNextColumn();
                if (gathered)
                    ImGui::Text("%.4f", times.gather);
                else
                    ImGui::TextDisabled("-");
                ImGui::TableNextColumn();
                ImGui::Text("%.4f", times.draw);
            });
            ImGui::EndTable();
        }

        std::optional<std::array<double, PassTimings::startupCount>> _startup;
        PassTimings _current, _live;
        double _nextUpdate{};
        bool _showLive{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
