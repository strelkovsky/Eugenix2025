#pragma once

#include "../RenderStats.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <span>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct PassTimings
    {
        static constexpr std::array names = {"Geometry + lighting", "SSAO + atmosphere",
                                             "Bloom (4 levels)",    "Composite + tone map",
                                             "FXAA + debug",        "ImGui + transition"};
        static constexpr unsigned startupCount = 3;
        static constexpr unsigned checkpoints = unsigned(names.size()) + startupCount - 1;

        std::array<double, names.size()> sums{};
        unsigned frames{};

        constexpr void add(std::span<const double> intervals)
        {
            if (intervals.size() != sums.size())
                return;
            for (size_t i = 0; i < sums.size(); ++i)
                sums[i] += intervals[i];
            ++frames;
        }

        constexpr double average(size_t i) const
        {
            return frames ? sums[i] / frames : 0.;
        }

        void print() const
        {
            if (!frames)
            {
                std::puts("Bistro GPU passes: N/A");
                return;
            }
            std::printf("Bistro GPU passes (%u frames)", frames);
            for (size_t i = 0; i < names.size(); ++i)
                std::printf(" | %s %.4f ms", names[i], average(i));
            std::puts("");
        }
    };

    // Only the camera pass. Exclude fullscreen triangles, the probe and the sun shadow.
    struct Visibility
    {
        uint32_t triangles{}, draws{}, visibleTriangles{};
        std::array<uint32_t, 3> levels{};
    };

    class Measurement
    {
      public:
        static constexpr unsigned warmup = 60, samples = 600;
        unsigned submitted{};
        bool finished{};
        double fps{}, gpu{}, cpu{}, triangles{}, draws{};
        std::array<double, samples> times{};
        double visibleParts{}, sceneDraws{}, sceneTriangles{}, visibleTriangles{};
        std::array<double, 3> levels{};
        bool culling{};
        unsigned queries{};
        PassTimings passes;

        float position() const
        {
            if (submitted < warmup)
                return 0.f;
            return float(std::min(submitted - warmup, samples - 1)) / samples;
        }

        void complete(const RenderStats& frame, VkExtent2D extent, std::span<const double> intervals,
                      Visibility camera)
        {
            if (finished)
                return;
            if (++_completed <= warmup)
            {
                _start = Clock::now();
                return;
            }
            if (frame.gpuMs)
            {
                passes.add(intervals);
                times[queries++] = *frame.gpuMs;
                gpu += *frame.gpuMs;
            }
            culling = frame.queue.frustumCulling;
            visibleParts += double(frame.queue.opaque);
            sceneDraws += camera.draws;
            sceneTriangles += camera.triangles;
            visibleTriangles += camera.visibleTriangles;
            for (size_t i = 0; i < levels.size(); ++i)
                levels[i] += camera.levels[i];
            cpu += frame.cpuMs;
            triangles += double(frame.triangles);
            draws += frame.drawCalls;
            if (_completed != warmup + samples)
                return;
            finished = true;
            const auto seconds = std::chrono::duration<double>(Clock::now() - _start).count();
            fps = samples / seconds;
            visibleParts /= samples;
            sceneDraws /= samples;
            sceneTriangles /= samples;
            visibleTriangles /= samples;
            for (auto& level : levels)
                level /= samples;
            cpu /= samples;
            triangles /= samples;
            draws /= samples;
            std::sort(times.begin(), times.begin() + queries);
            std::printf("Bistro %ux%u | %u frames %.3f s | %.2f FPS | CPU record %.3f ms | %.1f draws | %.0f "
                        "triangles",
                        extent.width, extent.height, samples, seconds, fps, cpu, draws, triangles);
            if (queries)
            {
                gpu /= queries;
                std::printf(" | GPU %.3f ms p95 %.3f ms p99 %.3f ms (%u queries)", gpu, percentile(95),
                            percentile(99), queries);
            }
            std::puts("");
            passes.print();
            std::fflush(stdout);
        }

        constexpr double rejectedPercent(uint32_t totalTriangles) const
        {
            return totalTriangles ? (1.0 - visibleTriangles / totalTriangles) * 100.0 : 0.;
        }

        constexpr double lodReduction() const
        {
            return visibleTriangles ? (1.0 - sceneTriangles / visibleTriangles) * 100.0 : 0.;
        }

        double percentile(unsigned p) const
        {
            return queries ? times[(queries * p + 99) / 100 - 1] : 0;
        }

      private:
        using Clock = std::chrono::steady_clock;
        Clock::time_point _start;
        unsigned _completed{};
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
