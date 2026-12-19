#include "RenderStats.h"
#include "Render/Vulkan/CommandState.h"
#include "Render/Vulkan/GpuTimestamps.h"
#include "Render/Vulkan/DeviceMemory.h"
#include "GfxBenchmark/Measurement.h"
#include "GfxBenchmark/DynamicResolution.h"
#include "GfxBenchmark/RayBuild.h"

namespace
{
    using namespace Eugenix::Vulkan;

    // Null handles are dummy keys. These checks record no Vulkan commands.
    constexpr bool checkStateCache()
    {
        CommandState state;
        if (!state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) ||
            !state.pipeline(VK_PIPELINE_BIND_POINT_COMPUTE, {}) ||
            state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) ||
            state.pipeline(VK_PIPELINE_BIND_POINT_COMPUTE, {}))
            return false;

        if (!state.vertex(0, {}, 0) || !state.vertex(1, {}, 0) || state.vertex(0, {}, 0) ||
            !state.vertex(0, {}, 64) || state.vertex(1, {}, 0))
            return false;

        if (!state.index({}, 0, VK_INDEX_TYPE_UINT16) || state.index({}, 0, VK_INDEX_TYPE_UINT16) ||
            !state.index({}, 0, VK_INDEX_TYPE_UINT32) || !state.index({}, 8, VK_INDEX_TYPE_UINT32))
            return false;

        const auto& counts = state.stats;
        if (counts.pipeline.issued != 2 || counts.pipeline.skipped != 2 ||
            counts.vertex.issued != 3 || counts.vertex.skipped != 2 ||
            counts.index.issued != 3 || counts.index.skipped != 1)
            return false;

        state = {};
        return state.vertex(0, {}, 64) && state.index({}, 8, VK_INDEX_TYPE_UINT32) &&
               state.pipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, {}) && !state.stats.pipeline.skipped;
    }

    constexpr bool checkBindingChanges()
    {
        Eugenix::Render::BindingCache<uint32_t> slot;
        Eugenix::Render::BindCount count;
        return slot.Update(0, true, count) && slot.Update(3, true, count) &&
               !slot.Update(3, true, count) && slot.Update(3, false, count) &&
               slot.Update(7, false, count) && slot.Update(3, true, count) &&
               count.issued == 5 && count.skipped == 1;
    }

    static_assert(checkStateCache());
    static_assert(checkBindingChanges());

    constexpr RenderStats indirectFrame()
    {
        RenderStats stats;
        ++stats.drawCalls;
        stats.geometry(36, 1, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        stats.geometry(18, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        stats.draw(3);
        return stats;
    }

    static_assert(indirectFrame().drawCalls == 2);
    static_assert(indirectFrame().draws == 3);
    static_assert(indirectFrame().instances == 4);
    static_assert(indirectFrame().triangles == 25);

    constexpr RenderStats nonListFrame()
    {
        RenderStats stats;
        stats.draw(12, 3, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY);
        stats.draw(4, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        stats.draw(2, 1, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        stats.draw(12, 1, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST);
        stats.draw(90, 1, VK_PRIMITIVE_TOPOLOGY_POINT_LIST);
        stats.bindSet(4, 1);
        stats.bindSet(0, 2);
        return stats;
    }

    static_assert(nonListFrame().triangles == 10);
    static_assert(nonListFrame().descriptorSets == 2);
    static_assert(nonListFrame().sampledImages == 4);
    static_assert(nonListFrame().uniformBuffers == 3);

    constexpr bool checkLightingGrid()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        const auto full = lightingGrid({1920, 1080}, Shading::Compute);
        const auto padded = lightingGrid({1920, 1080}, Shading::Compute16);
        const auto odd = lightingGrid({1023, 511}, Shading::Compute16);
        const auto tiny = lightingGrid({1, 1}, Shading::Compute);
        return full.width == 240 && full.height == 135 && padded.width == 120 && padded.height == 68 &&
               odd.width == 64 && odd.height == 32 && tiny.width == 1 && tiny.height == 1 &&
               lightingGrid({0, 1}, Shading::Compute).height == 0 &&
               lightingGrid({1, 1}, Shading::Forward).width == 0 &&
               lightingGrid({1, 1}, Shading::Deferred).width == 0;
    }

    constexpr bool checkDynamicResolution()
    {
        using Eugenix::Vulkan::Tutorial::Bistro::DynamicResolution;
        DynamicResolution drs;
        drs.enabled = true;
        drs.fps = 100;
        auto feed = [&](int count, double ms)
        {
            for (int i = 0; i < count; ++i)
                drs.complete({drs.level, true}, ms);
        };

        // One spike should not lower quality. Sustained pressure should lower it one step.
        feed(40, 10.);
        feed(1, 12.);
        feed(24, 10.);
        if (drs.level || drs.changes)
            return false;
        feed(12, 14.);
        if (drs.level != 1 || drs.changes != 1)
            return false;

        // Late slots are still counted against the level that actually rendered them.
        for (int i = 0; i < 32; ++i)
            drs.complete({0, true}, 30.);
        if (drs.level != 1 || drs.frames[0] + drs.frames[1] != 109 || drs.timed != 109)
            return false;
        feed(64, 9.);
        if (drs.level != 1)
            return false;
        feed(100, 25.);
        if (drs.level != 3)
            return false;
        feed(160, 4.);
        if (drs.level || drs.changes != 6)
            return false;

        drs.reset();
        for (int i = 0; i < 64; ++i)
            drs.complete({0, true}, std::nullopt);
        if (drs.timed || drs.frames[0] != 64 || drs.changes || drs.overBudget)
            return false;
        for (int i = 0; i < 16; ++i)
            drs.complete({0, false}, 20.);
        return drs.level == 1 && !drs.changes && !drs.timed && drs.fps == 100 && drs.enabled;
    }
    static_assert(checkDynamicResolution());

    constexpr bool checkTaaJitter(bool upscale)
    {
        using Eugenix::Vulkan::Tutorial::Bistro::taaJitter;
        std::array<float, 2> sum{};
        const unsigned phases = upscale ? 16 : 8;
        if (taaJitter(0, upscale) != sum)
            return false;
        for (unsigned i = 1; i <= phases; ++i)
        {
            const auto offset = taaJitter(i, upscale);
            if (offset != taaJitter(i + phases, upscale))
                return false;
            for (size_t j = 0; j < sum.size(); ++j)
            {
                if (offset[j] <= -.5f || offset[j] >= .5f)
                    return false;
                sum[j] += offset[j];
            }
        }
        return sum[0] == 0.f && sum[1] > -1e-6f && sum[1] < 1e-6f;
    }
    static_assert(checkTaaJitter(false) && checkTaaJitter(true));

    constexpr bool checkPassTimings()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        // A 32-bit counter rolls over inside the second interval.
        const uint64_t ticks[] = {0xfffffffc, 0xfffffffe, 2, 4, 6, 8, 12, 14, 16};
        double intervals[PassTimings::common]{};
        const auto total = GpuTimestamps::split(ticks, intervals, 32, 500'000);
        PassTimings passes;
        passes.add(intervals);
        passes.add({}); // Unsupported or unavailable timing must not dilute the average.
        passes.add(intervals);
        double sum = 0;
        for (size_t i = 0; i < passes.names.size(); ++i)
            sum += passes.average(i);
        PassTimings deferred;
        constexpr double split[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
        deferred.add(split, {{}, PassMode::Deferred});
        deferred.add(intervals); // Do not mix recording layouts after a mode switch.
        PassTimings rays;
        constexpr double traced[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        rays.add(traced, {{}, PassMode::Ray});
        rays.add(split, {{}, PassMode::Deferred});
        PassTimings soft;
        constexpr double filtered[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
        soft.add(filtered, {{}, PassMode::Soft});
        soft.add(traced, {{}, PassMode::Ray});
        PassTimings checkerboard;
        constexpr double filled[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        checkerboard.add(filled, {{}, PassMode::Checkerboard});
        checkerboard.add(filtered, {{}, PassMode::Soft});
        soft.add(filled, {{}, PassMode::Checkerboard});
        constexpr auto last = PassTimings::names.size() - 1;
        return checkerboard.frames == 1 && checkerboard.layout.mode == PassMode::Checkerboard &&
               checkerboard.average(4) == 5 &&
               checkerboard.average(5) == 6 && checkerboard.average(6) == 7 && checkerboard.average(last) == 12 &&
               soft.frames == 1 && soft.layout.mode == PassMode::Soft &&
               soft.average(3) == 4 && soft.average(4) == 0 &&
               soft.average(5) == 5 && soft.average(6) == 6 && soft.average(last) == 11 &&
               rays.frames == 1 && rays.layout.mode == PassMode::Ray && rays.average(3) == 4 &&
               rays.average(5) == 0 && rays.average(6) == 5 && rays.average(last) == 10 &&
               passes.frames == 2 && sum == total && total == 10 && passes.average(1) == 2 &&
               passes.layout.mode == PassMode::Forward && passes.average(6) == 0 &&
               passes.average(PassTimings::atmosphere) == 1 &&
               deferred.layout.mode == PassMode::Deferred && deferred.frames == 1 && deferred.average(3) == 0 &&
               deferred.average(5) == 0 && deferred.average(6) == 4 && deferred.average(last) == 9;
    }

    constexpr bool checkCullingTimings()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        constexpr CullLayout mdi{true}, bindless{true, true}, depth{true, true, true};
        constexpr CullLayout temporal{true, true, false, true};
        static_assert(temporal.checkpoints() == PassTimings::maxCullCheckpoints);
        constexpr double values[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
        constexpr auto full = std::size(values);
        PassTimings passes;
        passes.add(values, {temporal, PassMode::Checkerboard});
        passes.add({}, {temporal, PassMode::Checkerboard});
        passes.add(values, {temporal, PassMode::Checkerboard});
        passes.add(std::span(values).first(full - 1), {depth, PassMode::Checkerboard});
        const auto total = (passes.first + passes.main).mean(passes.frames);
        if (passes.frames != 2 || total.cull != 6 || total.gather != 8 || total.draw != 10 ||
            passes.average(0) != 6 || passes.average(1) != 4 || passes.average(2) != 18 ||
            passes.average(PassTimings::shadows) != 8 || passes.average(PassTimings::names.size() - 1) != 16)
            return false;

        for (auto layout : {mdi, bindless, depth, temporal, CullLayout{false, true, false, true}})
        {
            PassTimings forward;
            const size_t count = PassTimings::common + layout.checkpoints();
            forward.add(std::span(values).first(count), {layout});
            double sum = 0;
            for (double ms : forward.sums)
                sum += ms;
            if (forward.frames != 1 || forward.layout.mode != PassMode::Forward ||
                sum != double(count * (count + 1)) / 2)
                return false;
            if (layout == depth && (forward.first.cull != 1 || forward.first.gather != 0 ||
                                    forward.first.draw != 2 || forward.average(1) != 3 ||
                                    forward.main.cull != 4 || forward.main.gather != 5 || forward.main.draw != 6))
                return false;
            if (layout == mdi && (forward.main.cull != 3 || forward.main.gather != 0 || forward.main.draw != 4))
                return false;
            if (layout == bindless && forward.main.gather != 4)
                return false;
            if (!layout.enabled && forward.main.draw != 0)
                return false;
        }
        return true;
    }

    constexpr bool checkRayBuildOptions()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        constexpr auto trace = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        constexpr auto build = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
        constexpr auto compact = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
        if (buildPreference("") != BuildPreference::Trace || buildPreference("invalid"))
            return false;
        for (auto mode : {BuildPreference::Trace, BuildPreference::Build, BuildPreference::Driver})
        {
            const unsigned flags = mode == BuildPreference::Trace ? trace :
                                   mode == BuildPreference::Build ? build : 0;
            RayBuildOptions options{.preference = mode};
            if (buildPreference(preferenceName(mode)) != mode || options.bottomFlags(true) != flags)
                return false;
            options.compactBlas = true;
            if (options.bottomFlags(false) != flags || options.bottomFlags(true) != (flags | compact))
                return false;
        }
        return true;
    }

    constexpr bool checkShadowTimings()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        constexpr PassLayout soft{{}, PassMode::Soft, true};
        constexpr PassLayout unsplit{{}, PassMode::Checkerboard};
        static_assert(soft.intervals() == unsplit.intervals());
        constexpr double values[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35};
        const auto frame = std::span(values).first(soft.intervals());
        PassTimings passes;
        if (passes.add(frame, soft) != 15 || passes.historyMs != 5 || passes.spatialMs != 6 ||
            passes.average(PassTimings::denoise) != 11 || passes.average(PassTimings::lighting) != 7)
            return false;
        passes.add(frame, unsplit); // Equal size, different meaning.
        passes.add(frame.first(11), soft);
        if (passes.frames != 1 || passes.total() != 78 || passes.shadowTotal() != 15)
            return false;

        constexpr PassLayout full{{true, true, false, true}, PassMode::Checkerboard, true, true, true, true, true, true,
                                  false, true, true, true, Bloom::Lens, true, true, true, true, false, true, true};
        // The profiler reserves space for all optional labels even though
        // PCF contact shadows are not needed with ray queries.
        static_assert(full.intervals() + PassTimings::startupCount == PassTimings::checkpoints);
        constexpr PassLayout contacts{.mode = PassMode::Deferred, .contacts = true};
        PassTimings contactPasses;
        if (!contactPasses.add(std::span(values).first(contacts.intervals()), contacts) ||
            contactPasses.average(PassTimings::lighting) != 4 ||
            contactPasses.average(PassTimings::contacts) != 5 ||
            contactPasses.average(PassTimings::atmosphere) != 6 || contactPasses.shadowTotal() != 0)
            return false;
        constexpr PassLayout fxaaBlur{.motionBlur = true};
        PassTimings fxaa;
        if (!fxaa.add(std::span(values).first(fxaaBlur.intervals()), fxaaBlur) ||
            fxaa.average(PassTimings::motion) != 7 || fxaa.average(PassTimings::taaResolve) != 0 ||
            fxaa.average(PassTimings::motionBlur) != 8 || fxaa.average(PassTimings::presentation) != 9)
            return false;
        constexpr PassLayout cascades{.mode = PassMode::Deferred, .contacts = true, .cascades = true};
        PassTimings raster;
        if (raster.add(std::span(values).first(cascades.intervals()), cascades) != 1 ||
            raster.average(PassTimings::shadows) != 1 || raster.average(0) != 2 ||
            raster.average(PassTimings::lighting) != 5 || raster.average(PassTimings::contacts) != 6 ||
            raster.total() != 66)
            return false;

        PassTimings combined;
        combined.add(values, full);
        combined.add(values, full);
        return combined.frames == 2 && combined.total() == 1260 && combined.shadowTotal() == 76 &&
               combined.average(PassTimings::shadows) == 8 && combined.average(PassTimings::fill) == 9 &&
               combined.historyMs == 20 && combined.spatialMs == 22 &&
               combined.average(PassTimings::denoise) == 21 && combined.average(PassTimings::lighting) == 12 &&
               combined.average(PassTimings::ssrDepth) == 13 && combined.average(PassTimings::ssrTrace) == 14 &&
               combined.average(PassTimings::ssrTemporal) == 15 && combined.average(PassTimings::ssrSpatial) == 16 &&
               combined.average(PassTimings::giTrace) == 17 && combined.average(PassTimings::giFilter) == 18 &&
               combined.average(PassTimings::giResolve) == 19 &&
               combined.average(PassTimings::horizons) == 20 && combined.average(PassTimings::aoTemporal) == 21 &&
               combined.average(PassTimings::sky) == 23 && combined.average(PassTimings::exposure) == 24 &&
               combined.average(PassTimings::rain) == 25 && combined.average(PassTimings::bloom) == 26 &&
               combined.average(PassTimings::lens) == 27 && combined.average(PassTimings::motion) == 29 &&
               combined.average(PassTimings::taaResolve) == 30 && combined.average(PassTimings::dof) == 31 &&
               combined.average(PassTimings::motionBlur) == 32 && combined.average(PassTimings::droplets) == 33 &&
               combined.average(PassTimings::presentation) == 34 &&
               combined.average(PassTimings::names.size() - 1) == 35 && PassTimings{}.shadowPercent() == 0;
    }

    constexpr bool checkShadowGrid()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        const auto half = shadowGrid({1920, 1080}, true);
        const auto odd = shadowGrid({1441, 813}, true);
        return half.width == 120 && half.height == 135 && odd.width == 91 && odd.height == 102 &&
               shadowGrid({17, 1}, true).width == 2 && shadowGrid({17, 1}, false).width == 3 &&
               shadowGrid({1, 1}, true).width == 1 && shadowGrid({0, 1}, true).width == 0 &&
               shadowPhase({1, 1}, 1) == 1.f && shadowPhase({1, 3}, 1) == -1.f &&
               shadowPhase({17, 1}, 0) == 1.f && shadowPhase({17, 1}, 1) == -1.f;
    }

    constexpr bool checkLocalMemory()
    {
        VkPhysicalDeviceMemoryProperties props{};
        props.memoryHeapCount = 3;
        props.memoryHeaps[0] = {128, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        props.memoryHeaps[1] = {1024, 0};
        props.memoryHeaps[2] = {64, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        VkPhysicalDeviceMemoryBudgetPropertiesEXT estimates{};
        estimates.heapUsage[0] = 80;
        estimates.heapUsage[1] = 900;
        estimates.heapUsage[2] = 30;
        estimates.heapBudget[0] = 96;
        estimates.heapBudget[1] = 950;
        estimates.heapBudget[2] = 40;

        const auto local = DeviceLocalMemory::collect(props, &estimates);
        const auto fallback = DeviceLocalMemory::collect(props, nullptr);
        return local.capacity == 192 && local.usage == 110 && local.budget == 136 &&
               fallback.capacity == 192 && !fallback.usage && !fallback.budget;
    }

    constexpr bool checkBistroReduction()
    {
        Eugenix::Vulkan::Tutorial::Bistro::Measurement run;
        if (run.rejectedPercent(0) != 0 || run.lodReduction(0) != 0)
            return false;

        run.visibleTriangles = 600;
        run.sceneTriangles = 450;
        return run.rejectedPercent(1200) == 50 && run.lodReduction(1200) == 25;
    }

    constexpr bool checkIndirectCounters()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        constexpr GroupSummary groups[] = {{100, 75, {1, 1, 0}, 2}, {0, 0, {}, 2}, {40, 10, {0, 0, 1}, 1}};
        RenderStats frame;
        frame.draw(3);
        const auto camera = resolveIndirect(frame, groups, false, 5, false);
        if (frame.triangles != 86 || frame.drawCalls != 1 || frame.instances != 4 || frame.draws != 6 ||
            frame.queue.opaque != 3 || frame.queue.culled != 2 || frame.queue.tested != 5 ||
            camera.visibleTriangles != 140 || camera.triangles != 85 ||
            camera.levels != std::array<uint32_t, 3>{1, 1, 1})
            return false;

        RenderStats material;
        resolveIndirect(material, groups, true, 3, false);
        if (material.queue.opaque != 2 || material.queue.culled != 1 || material.instances != 3)
            return false;

        // Two adjacent ranges have merged. The invisible material contributes no command.
        constexpr GroupSummary compact[] = {{100, 75, {1, 1, 0}, 1}, {}, {40, 10, {0, 0, 1}, 1}};
        RenderStats merged;
        auto visible = resolveIndirect(merged, compact, false, 5, true);
        if (visible.indirectCommands != 2 || merged.draws != 2 || merged.instances != 2 ||
            merged.triangles != 85 || merged.queue.opaque != 3 || merged.queue.culled != 2)
            return false;

        RenderStats uncull;
        uncull.queue.frustumCulling = false;
        resolveIndirect(uncull, groups, false, 3, false);
        return uncull.queue.tested == 0 && uncull.queue.culled == 0;
    }

    constexpr bool checkOcclusionCounters()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        // Six primitives pass the frustum, two are hidden, four merge into three draws.
        constexpr GroupSummary surface[] = {{600, 350, {2, 1, 1}, 3, 2, 100}};
        constexpr GroupSummary depth[] = {{200, 50, {1, 0, 0}, 9}};
        RenderStats frame;
        auto camera = resolveIndirect(frame, surface, false, 9, true);
        resolveDepth(frame, camera, depth);
        Measurement run;
        run.sceneTriangles = camera.triangles;
        run.visibleTriangles = camera.visibleTriangles;
        run.saved = camera.saved;
        return frame.queue.culled == 3 && frame.queue.opaque == 6 && frame.triangles == 400 &&
               frame.instances == 4 && frame.draws == 12 && camera.depthTriangles == 50 &&
               camera.hidden == 2 && run.rejectedPercent(1200) == 50 && run.lodReduction(1200) == 25;
    }

    constexpr bool checkTemporalCounters()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        // First material has only early draws. Second has a late draw and one hidden primitive.
        constexpr GroupSummary early[] = {{0, 180, {1, 1, 0}, 2}, {}};
        constexpr GroupSummary late[] = {{240, 0, {}, 0}, {160, 60, {0, 0, 1}, 1, 1, 40}};
        RenderStats frame;
        auto camera = resolveIndirect(frame, late, false, 6, true, early);
        Measurement run;
        run.sceneTriangles = camera.triangles;
        run.visibleTriangles = camera.visibleTriangles;
        run.saved = camera.saved;
        RenderStats groups;
        resolveIndirect(groups, late, true, 3, true, early);
        return frame.queue.culled == 2 && frame.queue.opaque == 4 && groups.queue.opaque == 2 &&
               frame.triangles == 240 && frame.draws == 3 && camera.earlyTriangles == 180 &&
               camera.hidden == 1 && camera.levels[1] == 1 && camera.levels[2] == 1 &&
               run.rejectedPercent(800) == 50 && run.lodReduction(800) > 29.99 && run.lodReduction(800) < 30.01;
    }

    constexpr bool checkMeshletCounters()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        // Two batches of the same material. Six selected clusters, two outside and one hidden.
        constexpr uint32_t materials[] = {7, 7};
        constexpr GroupSummary early[] = {{0, 100, {2, 0, 0}, 1}, {}};
        constexpr GroupSummary late[] = {{160, 0, {}, 0, 0, 0, 3}, {240, 40, {0, 1, 0}, 1, 1, 60, 3}};
        RenderStats frame;
        auto camera = resolveIndirect(frame, late, false, 0, true, early, materials);
        Measurement run;
        run.candidates = camera.candidates;
        run.sceneTriangles = camera.triangles;
        run.visibleTriangles = camera.visibleTriangles;
        run.saved = camera.saved;
        // The parent and meshlet tests reject disjoint sets after the frustum test.
        constexpr GroupSummary layered[] = {{240, 0, {}, 0, 1, 40, 4, 2, 120}};
        RenderStats stats;
        auto hidden = resolveIndirect(stats, layered, false, 0, true, {}, std::span(materials).first(1));
        if (hidden.hidden != 3 || hidden.saved != 160 || hidden.parentHidden != 2 ||
            hidden.parentSaved != 120 || stats.queue.culled != 1 || stats.queue.ordered.materials != 1)
            return false;
        constexpr GroupSummary meshEarly[] = {{0, 100, {2, 0, 0}, 2}, {}};
        RenderStats single, temporal;
        auto full = resolveIndirect(single, meshEarly, false, 0, true, {}, materials, true);
        auto split = resolveIndirect(temporal, late, false, 0, true, meshEarly, materials, true);
        constexpr ConeCounts cones[] = {{1, 0, 0, 30}, {0, 1, 0, 40}};
        auto culled = split;
        auto after = temporal;
        resolveCones(after, culled, cones);
        MeshCounters counters{};
        counters.primitives[0] = {35, 3, 5, 7};
        counters.primitives[1] = {10, 4, 5, 1};
        counters.resolvePrimitives(culled);
        if (culled.primitiveMismatch || culled.primitives != std::array<uint32_t, 4>{45, 7, 10, 8})
            return false;
        Visibility incorrect{};
        counters.resolvePrimitives(incorrect);
        if (!incorrect.primitiveMismatch)
            return false;
        if (culled.coneRejected != 2 || culled.coneTriangles != 70 || culled.earlyTriangles != 70 ||
            culled.triangles != 70 || after.triangles != 70 || culled.levels[0] != 1 || culled.levels[1] != 0)
            return false;
        return full.indirectCommands == 1 && split.indirectCommands == 2 && temporal.draws == 2 &&
               temporal.triangles == frame.triangles && split.levels == camera.levels &&
               frame.queue.tested == 6 && frame.queue.culled == 2 && frame.queue.ordered.materials == 1 &&
               frame.triangles == 140 && frame.draws == 2 && camera.earlyTriangles == 100 &&
               run.rejectedPercent(1600) == 50 && run.lodReduction(1600) == 75;
    }

    constexpr bool checkMeshQueries()
    {
        using namespace Eugenix::Vulkan::Tutorial::Bistro;
        MeshQueryStats stats;
        Visibility camera;
        camera.triangles = 100;
        camera.earlyTriangles = 70;
        stats.add(camera, true);
        if (stats.frames || stats.average(stats.first) != 0.)
            return false;

        camera.generated = std::array<uint64_t, 2>{70, 30};
        stats.add(camera, true);
        camera.generated = std::array<uint64_t, 2>{100, 0};
        stats.add(camera, false);
        if (stats.differences || stats.frames != 2 || stats.average(stats.first) != 85 ||
            stats.average(stats.late) != 15)
            return false;

        // A correct total can hide a pass mix-up. Never truncate the hardware result to 32 bits.
        camera.generated = std::array<uint64_t, 2>{30, 70};
        stats.add(camera, true);
        camera.generated = std::array<uint64_t, 2>{(1ull << 32) + 100, 0};
        stats.add(camera, false);
        return stats.differences == 2 && stats.frames == 4 && stats.first == (1ull << 32) + 300;
    }

    static_assert(checkMeshQueries());
    static_assert(checkMeshletCounters());
    static_assert(checkTemporalCounters());
    static_assert(checkOcclusionCounters());
    static_assert(checkIndirectCounters());
    static_assert(checkBistroReduction());
    static_assert(checkPassTimings());
    static_assert(checkCullingTimings());
    static_assert(checkShadowTimings());
    static_assert(checkRayBuildOptions());
    static_assert(checkShadowGrid());
    static_assert(checkLightingGrid());
    static_assert(checkLocalMemory());

    // Non-unit timestampPeriod, wraparound and high bits outside timestampValidBits.
    static_assert(GpuTimestamps::milliseconds(0, 2'000'000, 64, 0.5) == 1.0);
    static_assert(GpuTimestamps::milliseconds(UINT64_MAX - 1, 2, 64, 250'000) == 1.0);
    static_assert(GpuTimestamps::milliseconds(0xFFFFFFFE, 0x200000002, 32, 250'000) == 1.0);
}
