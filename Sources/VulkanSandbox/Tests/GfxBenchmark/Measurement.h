#pragma once

#include "../RenderStats.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <optional>
#include <span>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    enum class Shading
    {
        Forward,
        Deferred,
        Compute,
        Compute16
    };

    constexpr const char* shadingName(Shading mode)
    {
        switch (mode)
        {
        case Shading::Compute:
            return "compute";
        case Shading::Compute16:
            return "compute16";
        case Shading::Deferred:
            return "deferred";
        default:
            return "forward";
        }
    }

    constexpr uint32_t lightingGroup(Shading mode)
    {
        return mode == Shading::Compute16 ? 16u : mode == Shading::Compute ? 8u : 0u;
    }

    constexpr VkExtent2D lightingGrid(VkExtent2D size, Shading mode)
    {
        const auto group = lightingGroup(mode);
        if (!group || !size.width || !size.height)
            return {};
        return {1 + (size.width - 1) / group, 1 + (size.height - 1) / group};
    }

    constexpr VkExtent2D shadowGrid(VkExtent2D size, bool checkerboard)
    {
        if (checkerboard)
            size.width = size.width / 2 + size.width % 2;
        return lightingGrid(size, Shading::Compute);
    }

    constexpr float shadowPhase(VkExtent2D size, uint32_t frame)
    {
        // A 1x1 image has no neighbours. Always trace the sole receiver.
        return (size.width == 1 && size.height == 1) || !(frame & 1) ? 1.f : -1.f;
    }

    // Saved with the submitted slot. A mode switch may happen before its fence signals.
    struct CullLayout
    {
        bool enabled{}, gather{}, depth{}, temporal{};

        constexpr bool operator==(const CullLayout&) const = default;

        constexpr unsigned checkpoints() const
        {
            // Depth-only occluders have no gather. Temporal streams both gather.
            const unsigned stream = 1u + gather;
            return enabled ? stream + (temporal ? stream : unsigned(depth)) : 0u;
        }
    };

    struct StreamTimings
    {
        double cull{}, gather{}, draw{};

        constexpr double add(std::span<const double> intervals, size_t& source, bool gathered)
        {
            const double c = intervals[source++];
            const double g = gathered ? intervals[source++] : 0.;
            const double d = intervals[source++];
            cull += c;
            gather += g;
            draw += d;
            return c + g + d;
        }

        constexpr StreamTimings operator+(const StreamTimings& other) const
        {
            return {cull + other.cull, gather + other.gather, draw + other.draw};
        }

        constexpr StreamTimings mean(unsigned frames) const
        {
            return frames ? StreamTimings{cull / frames, gather / frames, draw / frames} : StreamTimings{};
        }
    };

    struct PassTimings
    {
        static constexpr std::array names = {"Depth prepass", "Hi-Z build", "Geometry + lighting",
                                             "Ray shadows", "Shadow fill", "Shadow denoise",
                                             "Deferred lighting", "SSAO + atmosphere", "Bloom (4 levels)",
                                             "Composite + tone map", "FXAA + debug", "ImGui + transition"};
        static constexpr unsigned shadows = 3;
        static constexpr unsigned fill = 4;
        static constexpr unsigned denoise = 5;
        static constexpr unsigned lighting = 6;
        static constexpr unsigned startupCount = 3;
        static constexpr unsigned maxCullCheckpoints = 4;
        static constexpr unsigned checkpoints = unsigned(names.size()) + startupCount - 1 + maxCullCheckpoints;
        static constexpr size_t common = names.size() - 4;

        std::array<double, names.size()> sums{};
        unsigned frames{};
        bool deferred{}, rays{}, filtered{}, checkerboard{};
        CullLayout layout{};
        StreamTimings first, main;

        // Only the two geometry intervals are subdivided. Keep their original totals
        // in sums[] so frame time, percentages and old log parsers remain comparable.
        constexpr void addGeometry(std::span<const double> intervals, size_t& source)
        {
            if (layout.enabled && (layout.temporal || layout.depth))
                sums[0] += first.add(intervals, source, layout.temporal && layout.gather);
            else
                sums[0] += intervals[source++];
            sums[1] += intervals[source++]; // Hi-Z build
            if (layout.enabled)
                sums[2] += main.add(intervals, source, layout.gather);
            else
                sums[2] += intervals[source++];
        }

        constexpr bool active(size_t index) const
        {
            return (index != shadows || rays) && (index != fill || checkerboard) &&
                   (index != denoise || filtered) && (index != lighting || deferred);
        }

        constexpr void add(std::span<const double> intervals, CullLayout profile = {})
        {
            if (intervals.size() < profile.checkpoints() || (frames && profile != layout))
                return;
            // Each successive mode adds one interval, though fill runs before the filter.
            const size_t n = intervals.size() - profile.checkpoints();
            if (n < common || n > names.size() ||
                (frames && n != common + deferred + rays + filtered + checkerboard))
                return;
            deferred = n >= common + 1;
            rays = n >= common + 2;
            filtered = n >= common + 3;
            checkerboard = n == names.size();
            layout = profile;
            size_t source = 0;
            addGeometry(intervals, source);
            for (size_t i = shadows; i < names.size(); ++i)
                if (active(i))
                    sums[i] += intervals[source++];
            ++frames;
        }

        constexpr double average(size_t i) const
        {
            return frames ? sums[i] / frames : 0.;
        }

        constexpr const char* label(size_t index, bool temporal, Shading shading) const
        {
            if (index == lighting && lightingGroup(shading))
                return "Compute lighting";
            if (deferred && index == 0 && temporal)
                return "Early G-Buffer";
            if (deferred && index == 2)
                return temporal ? "Late G-Buffer" : "G-Buffer";
            if (temporal && index == 0)
                return "Early geometry";
            if (temporal && index == 2)
                return "Late geometry";
            return names[index];
        }

        // Both the panel and the log show the same non-overlapping intervals.
        void streams(const auto& emit) const
        {
            if (!frames || !layout.enabled)
                return;
            if (layout.temporal || layout.depth)
                emit(layout.temporal ? "Early" : "Depth", first.mean(frames), layout.temporal && layout.gather);
            emit(layout.temporal ? "Late" : "Main", main.mean(frames), layout.gather);
            if (layout.temporal || layout.depth)
                emit("Total", (first + main).mean(frames), layout.gather);
        }

        void print(bool temporal, Shading shading) const
        {
            if (!frames)
            {
                std::puts("Bistro GPU passes: N/A");
                return;
            }
            std::printf("Bistro GPU passes (%u frames)", frames);
            for (size_t i = 0; i < names.size(); ++i)
                if (active(i))
                    std::printf(" | %s %.4f ms", label(i, temporal, shading), average(i));
            std::puts("");
            if (layout.enabled)
            {
                std::printf("Bistro GPU culling (%u frames)", frames);
                streams([](const char* name, StreamTimings times, bool gathered)
                {
                    std::printf(" | %s cull %.4f ms", name, times.cull);
                    if (gathered)
                        std::printf(" | %s gather %.4f ms", name, times.gather);
                    std::printf(" | %s draw %.4f ms", name, times.draw);
                });
                std::puts("");
            }
        }
    };

    // Only the camera pass. Exclude fullscreen triangles, the probe and the sun shadow.
    struct Visibility
    {
        uint32_t triangles{}, draws{}, visibleTriangles{}, indirectCommands{};
        uint32_t coneRejected{}, coneTriangles{};
        bool primitiveMismatch{};
        std::optional<std::array<uint64_t, 2>> generated; // Early or single, then late.
        std::array<uint32_t, 4> primitives{}; // Kept, outside viewport, no sample center, back-facing.
        uint32_t hidden{}, saved{}, depthTriangles{}, earlyTriangles{}, candidates{};
        std::array<uint32_t, 3> levels{};
    };

    // A workgroup writes one of these per material or meshlet batch using the std430 layout of BistroCull.comp.
    struct GroupSummary
    {
        uint32_t original{}, triangles{};
        std::array<uint32_t, 3> levels{};
        uint32_t drawCount{}, hidden{}, saved{}, candidates{};
    };
    static_assert(sizeof(GroupSummary) == 36);

    constexpr Visibility resolveIndirect(RenderStats& frame, std::span<const GroupSummary> summaries,
                                         bool byMaterial, size_t partCount, bool compact,
                                         std::span<const GroupSummary> early = {},
                                         std::span<const uint32_t> batchMaterials = {}, bool meshShader = false)
    {
        Visibility camera;
        size_t materials = 0;
        uint32_t lastMaterial = UINT32_MAX;
        for (size_t batch = 0; batch < summaries.size(); ++batch)
        {
            const auto& group = summaries[batch];
            if (batchMaterials.empty())
                materials += group.original != 0;
            else if ((group.triangles || group.hidden || (!early.empty() && early[batch].triangles)) &&
                     lastMaterial != batchMaterials[batch])
            {
                lastMaterial = batchMaterials[batch];
                ++materials;
            }
            camera.candidates += group.candidates;
            camera.visibleTriangles += group.original;
            camera.triangles += group.triangles;
            camera.indirectCommands += group.drawCount;
            camera.hidden += group.hidden;
            camera.saved += group.saved;
            for (size_t i = 0; i < camera.levels.size(); ++i)
                camera.levels[i] += group.levels[i];
        }
        // Temporal late summaries already contain all frustum totals. Only add early draw work.
        for (const auto& group : early)
        {
            camera.earlyTriangles += group.triangles;
            camera.triangles += group.triangles;
            camera.indirectCommands += group.drawCount;
            for (size_t i = 0; i < camera.levels.size(); ++i)
                camera.levels[i] += group.levels[i];
        }
        const auto primitives = camera.levels[0] + camera.levels[1] + camera.levels[2];
        // For mesh draws each local entry is a workgroup. Gather emits one command per pass.
        if (meshShader)
            camera.indirectCommands = early.empty() ? 1u : 2u;
        frame.triangles += camera.triangles;
        frame.draws += camera.indirectCommands;
        frame.instances += compact ? camera.indirectCommands : primitives;
        auto& queue = frame.queue;
        ++queue.queues;
        // Queue counters describe frustum rejection only. Hi-Z is measured after LOD selection.
        queue.opaque = byMaterial ? materials : primitives + camera.hidden;
        if (queue.frustumCulling)
        {
            queue.tested = batchMaterials.empty() ? partCount : camera.candidates;
            queue.culled = queue.tested - queue.opaque;
        }
        queue.largestBatch = queue.opaque ? 1 : 0;
        queue.ordered = queue.submitted = {materials ? 1u : 0u, materials, queue.opaque, queue.opaque};
        return camera;
    }

    struct ConeCounts
    {
        uint32_t lod0{}, lod1{}, lod2{}, triangles{};
    };
    static_assert(sizeof(ConeCounts) == 16);

    struct MeshCounters
    {
        std::array<ConeCounts, 2> cones;
        std::array<std::array<uint32_t, 4>, 2> primitives;

        // Count actual rasterizer input separately from the work submitted to mesh shaders.
        constexpr void resolvePrimitives(Visibility& camera) const
        {
            for (const auto& pass : primitives)
                for (size_t i = 0; i < pass.size(); ++i)
                    camera.primitives[i] += pass[i];
            const auto& [kept, outside, small, back] = camera.primitives;
            camera.primitiveMismatch = kept + outside + small + back != camera.triangles;
        }
    };
    static_assert(sizeof(MeshCounters) == 64);

    // Counters from both task passes arrive after the frame fence. Frustum/Hi-Z totals
    // are measured before cone rejection, while actual mesh work excludes rejected clusters.
    constexpr void resolveCones(RenderStats& frame, Visibility& camera, std::span<const ConeCounts> rejected)
    {
        camera.earlyTriangles -= rejected[0].triangles;
        for (const auto& pass : rejected)
        {
            camera.coneRejected += pass.lod0 + pass.lod1 + pass.lod2;
            camera.coneTriangles += pass.triangles;
            camera.levels[0] -= pass.lod0;
            camera.levels[1] -= pass.lod1;
            camera.levels[2] -= pass.lod2;
        }
        camera.triangles -= camera.coneTriangles;
        frame.triangles -= camera.coneTriangles;
    }

    constexpr void resolveDepth(RenderStats& frame, Visibility& camera,
                                std::span<const GroupSummary> summaries)
    {
        for (const auto& group : summaries)
        {
            camera.depthTriangles += group.triangles;
            frame.triangles += group.triangles;
            frame.draws += group.drawCount;
            frame.instances += group.levels[0] + group.levels[1] + group.levels[2];
        }
    }

    struct MeshQueryStats
    {
        uint64_t first{}, late{};
        unsigned frames{}, differences{};

        constexpr void add(const Visibility& camera, bool temporal)
        {
            if (!camera.generated)
                return;
            const auto [a, b] = *camera.generated;
            first += a;
            late += b;
            ++frames;
            // Visibility includes all mesh outputs after cone tests, before gl_CullPrimitiveEXT.
            const auto expected = temporal ? camera.earlyTriangles : camera.triangles;
            if (a != expected || b != camera.triangles - expected)
                ++differences;
        }

        constexpr double average(uint64_t total) const
        {
            return frames ? double(total) / frames : 0.;
        }
    };

    class Measurement
    {
      public:
        static constexpr unsigned warmup = 60, samples = 600;
        unsigned submitted{};
        bool finished{};
        double fps{}, gpu{}, cpu{}, triangles{}, draws{};
        std::array<double, samples> times{};
        double visibleParts{}, sceneDraws{}, sceneTriangles{}, visibleTriangles{}, indirectCommands{};
        std::array<double, 3> levels{};
        double coneRejected{}, coneTriangles{};
        unsigned primitiveMismatches{};
        MeshQueryStats meshQueries;
        std::array<double, 4> primitives{};
        double hidden{}, saved{}, depthTriangles{}, earlyTriangles{}, candidates{};
        bool culling{}, temporal{};
        unsigned queries{};
        Shading shading{};
        PassTimings passes;

        bool awaitingFirstFrame() const
        {
            return _completed == 0;
        }

        float position() const
        {
            if (submitted < warmup)
                return 0.f;
            return float(std::min(submitted - warmup, samples - 1)) / samples;
        }

        void complete(const RenderStats& frame, VkExtent2D extent, std::span<const double> intervals,
                      Visibility camera, CullLayout profile)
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
                passes.add(intervals, profile);
                times[queries++] = *frame.gpuMs;
                gpu += *frame.gpuMs;
            }
            culling = frame.queue.frustumCulling;
            visibleParts += double(frame.queue.opaque);
            sceneDraws += camera.draws;
            indirectCommands += camera.indirectCommands;
            sceneTriangles += camera.triangles;
            coneRejected += camera.coneRejected;
            coneTriangles += camera.coneTriangles;
            primitiveMismatches += camera.primitiveMismatch;
            meshQueries.add(camera, temporal);
            for (size_t i = 0; i < primitives.size(); ++i)
                primitives[i] += camera.primitives[i];
            hidden += camera.hidden;
            saved += camera.saved;
            depthTriangles += camera.depthTriangles;
            earlyTriangles += camera.earlyTriangles;
            candidates += camera.candidates;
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
            indirectCommands /= samples;
            sceneTriangles /= samples;
            coneRejected /= samples;
            coneTriangles /= samples;
            for (auto& count : primitives)
                count /= samples;
            hidden /= samples;
            saved /= samples;
            depthTriangles /= samples;
            earlyTriangles /= samples;
            candidates /= samples;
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
            passes.print(temporal, shading);
            std::fflush(stdout);
        }

        // Primitive mode tests the frustum before LOD selection. Meshlets select their
        // parent's LOD first, then test the clusters. Exclude Hi-Z from both reductions.
        static constexpr double reduction(double before, double after)
        {
            return before ? (1.0 - after / before) * 100.0 : 0.;
        }

        constexpr double rejectedPercent(uint32_t totalTriangles) const
        {
            return candidates ? reduction(visibleTriangles, sceneTriangles + saved + coneTriangles)
                              : reduction(totalTriangles, visibleTriangles);
        }

        constexpr double lodReduction(uint32_t totalTriangles) const
        {
            return candidates ? reduction(totalTriangles, visibleTriangles)
                              : reduction(visibleTriangles, sceneTriangles + saved + coneTriangles);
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
