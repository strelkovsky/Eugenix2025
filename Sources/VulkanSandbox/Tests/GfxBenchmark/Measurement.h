#pragma once

#include "../RenderStats.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <numeric>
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

    // Interval count alone is ambiguous: soft with a split filter has as many
    // timestamps as checkerboard without the split.
    enum class PassMode
    {
        Forward,
        Deferred,
        Ray,
        Soft,
        Checkerboard
    };

    // Centred Halton (2,3) cycle in pixel units. Use the exact centre on a camera cut.
    constexpr std::array<float, 2> taaJitter(unsigned frame, bool upscale = false)
    {
        if (!frame)
            return {};
        if (upscale)
        {
            // Twice as many phases for the larger input pixel footprint.
            constexpr float x[] = {16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30, 1};
            constexpr float y[] = {9, 18, 3, 12, 21, 6, 15, 24, 1, 10, 19, 4, 13, 22, 7, 16};
            const auto i = (frame - 1) % std::size(x);
            return {(x[i] - 15.0625f) / 32.f, (y[i] - 12.5f) / 27.f};
        }
        constexpr float x[] = { .5f, .25f, .75f, .125f, .625f, .375f, .875f, .0625f };
        constexpr float y[] = { 3, 6, 1, 4, 7, 2, 5, 8 };
        const auto i = (frame - 1) % std::size(x);
        return {x[i] - .4453125f, y[i] / 9.f - .5f};
    }

    enum class Bloom
    {
        Classic,
        Advanced,
        Lens
    };

    struct PassLayout
    {
        CullLayout cull{};
        PassMode mode{};
        bool profileShadows{};
        bool ssr{};
        bool temporalSSR{};
        bool gtao{}, temporalAO{};
        bool taa{}, contacts{}, volumetrics{}, sky{}, exposure{};
        Bloom bloom{};
        bool grading{}, dof{}, motionBlur{}, ssgi{}, cascades{}, rain{}, droplets{}, tsr{};
        bool skipLighting{}, skipAir{}, skipBloom{};

        constexpr bool splitFilter() const
        {
            return profileShadows && mode >= PassMode::Soft;
        }

        constexpr bool operator==(const PassLayout&) const = default;

        constexpr size_t intervals() const
        {
            constexpr size_t common = 8; // Geometry, Hi-Z and five final passes.
            return common - skipAir - skipBloom + cull.checkpoints() +
                   (mode >= PassMode::Deferred && !skipLighting) + (mode >= PassMode::Ray || cascades) +
                   (mode >= PassMode::Soft) + (mode == PassMode::Checkerboard) + splitFilter() +
                   (ssr ? 2 : 0) + (ssr && temporalSSR ? 2 : 0) + 3 * ssgi + gtao + (gtao && temporalAO) +
                   (taa || motionBlur) + taa + contacts + sky + exposure + rain + (!skipBloom && bloom == Bloom::Lens) + dof +
                   motionBlur + droplets;
        }
    };

    struct PassTimings
    {
        static constexpr std::array names = {"Depth prepass", "Hi-Z build", "Geometry + lighting",
                                             "Ray shadows", "Shadow fill", "Shadow denoise",
                                             "Deferred lighting", "Contact shadows", "SSR depth", "SSR trace + resolve",
                                             "SSR temporal", "SSR spatial",
                                             "SSGI trace", "SSGI filter", "SSGI resolve",
                                             "GTAO horizons", "GTAO temporal",
                                             "SSAO + atmosphere", "Physical sky", "Auto exposure",
                                             "Rain streaks", "Bloom (4 levels)", "Lens effects",
                                             "Composite + tone map", "Motion vectors", "TAA resolve",
                                             "Depth of field", "Motion blur", "Lens droplets",
                                             "FXAA + debug", "ImGui + transition"};
        static constexpr unsigned shadows = 3;
        static constexpr unsigned fill = 4;
        static constexpr unsigned denoise = 5;
        static constexpr unsigned lighting = 6;
        static constexpr unsigned contacts = 7;
        static constexpr unsigned ssrDepth = 8, ssrTrace = 9, ssrTemporal = 10, ssrSpatial = 11;
        static constexpr unsigned giTrace = 12, giFilter = 13, giResolve = 14;
        static constexpr unsigned horizons = 15, aoTemporal = 16, atmosphere = 17, sky = 18, exposure = 19;
        static constexpr unsigned rain = 20, bloom = 21, lens = 22;
        static constexpr unsigned composite = 23, motion = 24, taaResolve = 25, dof = 26, motionBlur = 27;
        static constexpr unsigned droplets = 28, presentation = 29;
        static constexpr unsigned startupCount = 3;
        static constexpr unsigned maxCullCheckpoints = 4;
        static constexpr auto common = PassLayout{}.intervals();
        static_assert(common + 23 == names.size());
        static constexpr unsigned maxShadowCheckpoints = 1;
        static constexpr unsigned checkpoints = unsigned(names.size()) + startupCount - 1 +
                                                maxCullCheckpoints + maxShadowCheckpoints;

        std::array<double, names.size()> sums{};
        unsigned frames{};
        PassLayout layout{};
        StreamTimings first, main;
        double historyMs{}, spatialMs{};

        // Keep the original pass totals in sums[] for frame percentages and log parsers.
        constexpr void addGeometry(std::span<const double> intervals, size_t& source)
        {
            if (layout.cull.enabled && (layout.cull.temporal || layout.cull.depth))
                sums[0] += first.add(intervals, source, layout.cull.temporal && layout.cull.gather);
            else
                sums[0] += intervals[source++];
            sums[1] += intervals[source++]; // Hi-Z build
            if (layout.cull.enabled)
                sums[2] += main.add(intervals, source, layout.cull.gather);
            else
                sums[2] += intervals[source++];
        }

        constexpr bool active(size_t index) const
        {
            return (index != shadows || layout.cascades || layout.mode >= PassMode::Ray) &&
                   (index != fill || layout.mode == PassMode::Checkerboard) &&
                   (index != denoise || layout.mode >= PassMode::Soft) &&
                   (index != lighting || (layout.mode >= PassMode::Deferred && !layout.skipLighting)) &&
                   (index != atmosphere || !layout.skipAir) &&
                   (index != bloom || !layout.skipBloom) &&
                   (index != contacts || layout.contacts) &&
                   ((index != ssrDepth && index != ssrTrace) || layout.ssr) &&
                   ((index != ssrTemporal && index != ssrSpatial) || (layout.ssr && layout.temporalSSR)) &&
                   (index != dof || layout.dof) &&
                   (index != lens || (!layout.skipBloom && layout.bloom == Bloom::Lens)) &&
                   (index != exposure || layout.exposure) &&
                   (index != rain || layout.rain) &&
                   (index != sky || layout.sky) &&
                   (index < giTrace || index > giResolve || layout.ssgi) &&
                   (index != horizons || layout.gtao) &&
                   (index != aoTemporal || (layout.gtao && layout.temporalAO)) &&
                   (index != motion || layout.taa || layout.motionBlur) &&
                   (index != taaResolve || layout.taa) &&
                   (index != motionBlur || layout.motionBlur) && (index != droplets || layout.droplets);
        }

        // Return this frame's shadow cost for percentiles, excluding lighting and AS setup.
        constexpr std::optional<double> add(std::span<const double> intervals, PassLayout profile = {})
        {
            if (intervals.size() != profile.intervals() || (frames && profile != layout))
                return std::nullopt;
            layout = profile;
            size_t source = 0;
            // Raster cascades and ray shadows are mutually exclusive. The atlas
            // update uses the shadow timing slot but precedes camera geometry.
            const bool raster = layout.cascades && layout.mode < PassMode::Ray;
            double shadowMs = raster ? intervals[source++] : 0.;
            sums[shadows] += shadowMs;
            addGeometry(intervals, source);
            for (size_t i = raster ? lighting : shadows; i < names.size(); ++i)
            {
                if (!active(i))
                    continue;
                double ms = intervals[source++];
                if (i == denoise && layout.splitFilter())
                {
                    historyMs += ms;
                    const double spatial = intervals[source++];
                    spatialMs += spatial;
                    ms += spatial;
                }
                if (i < lighting)
                    shadowMs += ms;
                sums[i] += ms;
            }
            ++frames;
            return shadowMs;
        }

        constexpr double shadowTotal() const
        {
            return sums[shadows] + sums[fill] + sums[denoise];
        }

        constexpr double total() const
        {
            return std::accumulate(sums.begin(), sums.end(), 0.);
        }

        constexpr double shadowPercent() const
        {
            const double frame = total();
            return frame > 0. ? 100. * shadowTotal() / frame : 0.;
        }

        void shadowStages(const auto& emit) const
        {
            if (!frames || !layout.profileShadows)
                return;
            emit("Trace", average(shadows));
            if (layout.mode == PassMode::Checkerboard)
                emit("Fill", average(fill));
            if (layout.mode >= PassMode::Soft)
            {
                emit("Temporal", historyMs / frames);
                emit("Spatial", spatialMs / frames);
            }
        }

        constexpr double average(size_t i) const
        {
            return frames ? sums[i] / frames : 0.;
        }

        constexpr const char* label(size_t index, bool temporal, Shading shading) const
        {
            // The common timeline retains two timestamp intervals even on a single pass.
            if (index < 2 && !temporal && !layout.cull.depth)
                return index == 0 ? "Depth skipped" : "Hi-Z skipped";
            if (index == shadows && layout.cascades && layout.mode < PassMode::Ray)
                return "CSM update";
            if (index == bloom && layout.bloom != Bloom::Classic)
                return "Advanced bloom";
            if (index == taaResolve && layout.tsr)
                return "TSR resolve";
            if (index == composite && (layout.taa || layout.dof || layout.motionBlur))
                return "HDR composite";
            if (index == presentation && layout.grading)
                return layout.taa ? "Tone map + LUT" : "FXAA + LUT";
            if (index == presentation && layout.taa)
                return "Tone map + debug";
            if (index == atmosphere && layout.volumetrics)
                return layout.gtao ? "Volumetric lighting" : "SSAO + volumetric lighting";
            if (index == atmosphere && layout.gtao)
                return "Atmosphere";
            if (index == lighting && lightingGroup(shading))
                return "Compute lighting";
            if (layout.mode >= PassMode::Deferred && index == 0 && temporal)
                return "Early G-Buffer";
            if (layout.mode >= PassMode::Deferred && index == 2)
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
            const auto& cull = layout.cull;
            if (!frames || !cull.enabled)
                return;
            if (cull.temporal || cull.depth)
                emit(cull.temporal ? "Early" : "Depth", first.mean(frames), cull.temporal && cull.gather);
            emit(cull.temporal ? "Late" : "Main", main.mean(frames), cull.gather);
            if (cull.temporal || cull.depth)
                emit("Total", (first + main).mean(frames), cull.gather);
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
            if (layout.cull.enabled)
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
        uint32_t parentHidden{}, parentSaved{}; // Subset of hidden and saved, counted in meshlets and triangles.
        std::array<uint32_t, 3> levels{};
    };

    // A workgroup writes one of these per material or meshlet batch using the std430 layout of BistroCull.comp.
    struct GroupSummary
    {
        uint32_t original{}, triangles{};
        std::array<uint32_t, 3> levels{};
        uint32_t drawCount{}, hidden{}, saved{}, candidates{};
        uint32_t parentHidden{}, parentSaved{};
    };
    static_assert(sizeof(GroupSummary) == 44);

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
            else if ((group.triangles || group.hidden || group.parentHidden ||
                      (!early.empty() && early[batch].triangles)) &&
                     lastMaterial != batchMaterials[batch])
            {
                lastMaterial = batchMaterials[batch];
                ++materials;
            }
            camera.candidates += group.candidates;
            camera.visibleTriangles += group.original;
            camera.triangles += group.triangles;
            camera.indirectCommands += group.drawCount;
            camera.hidden += group.hidden + group.parentHidden;
            camera.saved += group.saved + group.parentSaved;
            camera.parentHidden += group.parentHidden;
            camera.parentSaved += group.parentSaved;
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
        std::array<double, samples> times{}, shadowTimes{};
        double visibleParts{}, sceneDraws{}, sceneTriangles{}, visibleTriangles{}, indirectCommands{};
        std::array<double, 3> levels{};
        double coneRejected{}, coneTriangles{};
        unsigned primitiveMismatches{};
        MeshQueryStats meshQueries;
        std::array<double, 4> primitives{};
        double hidden{}, saved{}, depthTriangles{}, earlyTriangles{}, candidates{}, outsideTriangles{};
        double parentHidden{}, parentSaved{};
        bool culling{}, occlusion{}, temporal{};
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
                      Visibility camera, PassLayout profile)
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
                if (auto shadow = passes.add(intervals, profile); shadow && profile.profileShadows)
                    shadowTimes[passes.frames - 1] = *shadow;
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
            parentHidden += camera.parentHidden;
            parentSaved += camera.parentSaved;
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
            // Subtract exact triangle totals before averaging. Subtracting separately rounded
            // averages can report negative zero when the frustum test is disabled.
            if (candidates)
                outsideTriangles = (visibleTriangles - sceneTriangles - saved - coneTriangles) / samples;
            sceneTriangles /= samples;
            coneRejected /= samples;
            coneTriangles /= samples;
            for (auto& count : primitives)
                count /= samples;
            hidden /= samples;
            saved /= samples;
            parentHidden /= samples;
            parentSaved /= samples;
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
            if (passes.frames && passes.layout.profileShadows)
            {
                std::sort(shadowTimes.begin(), shadowTimes.begin() + passes.frames);
                std::printf("Bistro GPU shadows (%u frames)", passes.frames);
                passes.shadowStages([](const char* name, double ms)
                {
                    std::printf(" | %s %.4f ms", name, ms);
                });
                std::printf(" | Total %.4f ms | %.2f%% GPU | p95 %.4f ms | p99 %.4f ms\n",
                            passes.shadowTotal() / passes.frames, passes.shadowPercent(),
                            shadowPercentile(95), shadowPercentile(99));
            }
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

        double shadowPercentile(unsigned p) const
        {
            return passes.frames ? shadowTimes[(passes.frames * p + 99) / 100 - 1] : 0;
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
