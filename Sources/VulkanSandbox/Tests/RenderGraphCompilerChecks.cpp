#include "GfxBenchmark/BloomGraph.h"
#include "GfxBenchmark/LightingGraph.h"
#include "GfxBenchmark/CullingGraph.h"
#include "GfxBenchmark/PyramidGraph.h"
#include "GfxBenchmark/FrameImageLayouts.h"
#include "Render/Vulkan/GraphImageCache.h"
#include "Render/Vulkan/GraphImageBudget.h"
#include "Render/Vulkan/GraphMemoryCapture.h"
#include "Render/Vulkan/GraphMemoryAttribution.h"
#include "Render/Vulkan/GraphHeapAnalysis.h"
#include <chrono>
#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Tutorial::Bistro;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    using Graph = RenderGraphCompiler<int>;
    // A replacement discards old pixels. Live reads of an older version still
    // have to finish before it, even with an unused writer between the two.
    Graph reuse(2);
    reuse.add({.op = 30, .output = {0, 3}, .discard = true});
    reuse.add({.op = 20, .output = {0, 2}, .discard = true});
    reuse.add({10, {0}, {}});
    reuse.add({11, {1}, {{0}}});
    const auto replacement = reuse.compile({0});
    CHECK(replacement && replacement->culled == 3 && replacement->steps.front().pass.op == 30);
    const auto retained = reuse.compile({0, 1});
    CHECK(retained && retained->skipped == std::vector<int>{20});
    CHECK(retained->steps[1].pass.op == 11 && retained->steps[2].pass.op == 30);
    CHECK(!retained->steps.back().load() && retained->steps.back().predecessors.size() == 2);

    Graph graph(5);
    CHECK(!graph.importImage(5) && graph.importImage(0));
    // The blend is declared first. A reader of the old version must run before it.
    graph.add({30, {1, 2}, {}});
    graph.add({10, {1}, {{0, 0}}});
    graph.add({20, {2}, {{1}, {1}}});
    graph.add({40, {3}, {{1, 2}, {2}}});
    graph.add({99, {4}, {{0, 0}}});
    auto plan = graph.compile({3});
    CHECK(plan && plan->culled == 1 && plan->steps.size() == 4 && plan->edges == 5);
    for (size_t i = 0; i < plan->steps.size(); ++i)
    {
        const auto& step = plan->steps[i];
        CHECK(step.pass.op == 10 * (i + 1));
        for (auto dep : step.predecessors)
            CHECK(dep < i);
    }
    CHECK(plan->steps[1].sampleBefore == std::vector<GraphImageSlice>{{1}});
    CHECK(plan->steps[2].load() && plan->steps[2].predecessors.size() == 2);
    CHECK(plan->steps[3].sampleBefore == std::vector<GraphImageSlice>({{1}, {2}}));
    CHECK(plan->steps[3].sampleAfter == std::vector<GraphImageSlice>{{3}});
    CHECK(plan->intervals[1].first == 0 && plan->intervals[1].last == 3);
    CHECK(plan->intervals[3].exported && plan->intervals[4].first == SIZE_MAX);
    CHECK(!graph.compile({}) && !graph.compile({0}) && !graph.compile({5}));
    const auto trimmed = graph.compile({1});
    CHECK(trimmed && trimmed->steps.size() == 2); // Dead reader must not pin an old version.

    Graph overflow(2);
    CHECK(overflow.importImage(1));
    overflow.add({1, {0}, std::vector<Graph::Version>(Graph::maxInputs + 1, {1, 0})});
    CHECK(!overflow.compile({0}));

    Graph invalid(3);
    invalid.add({1, {1}, {{2}}});
    CHECK(!invalid.compile({1}));
    invalid.add({2, {2}, {{1}}});
    CHECK(!invalid.compile({1})); // Cycle
    Graph duplicate(1);
    duplicate.add({1, {0}, {}});
    duplicate.add({2, {0}, {}});
    CHECK(!duplicate.compile({0}));
    Graph missing(2);
    missing.add({1, {0, 2}, {}});
    CHECK(!missing.compile({0}));
    Graph feedback(1);
    feedback.add({1, {0}, {{0}}});
    CHECK(!feedback.compile({0}));
    Graph imported(1);
    CHECK(imported.importImage(0));
    imported.add({1, {0}, {}});
    CHECK(!imported.compile({0}));

    for (auto mode : {Bloom::Classic, Bloom::Advanced, Bloom::Lens})
    {
        auto bloom = BloomGraph::compile(mode);
        CHECK(bloom);
        const size_t count = mode == Bloom::Classic ? 4 : mode == Bloom::Advanced ? 10 : 11;
        CHECK(bloom->steps.size() == count && bloom->transitions == count * 2);
        CHECK(bloom->culled == (mode == Bloom::Advanced ? 1 : 0));
        CHECK(bloom->intervals[BloomGraph::lens].exported == (mode == Bloom::Lens));
        CHECK(bloom->steps.back().pass.checkpoint && bloom->steps.back().sampleAfter.size() == 1);
        for (size_t i = 0; i < count; ++i)
        {
            const auto& step = bloom->steps[i];
            CHECK(step.pass.output.image == (i < 6 ? i : i < 10 ? 10 - i : BloomGraph::lens));
            CHECK(step.load() == (i >= 6 && i < 10));
            CHECK(step.sampleBefore.size() == (i == 0 || i == 10 ? 0 : 1));
        }
    }
    Graph mixed(5);
    CHECK(mixed.importImage(0, Graph::Import::Attachment));
    CHECK(!mixed.importImage(0) && mixed.importImage(4, Graph::Import::Attachment));
    mixed.add({3, {3}, {{2}}});
    mixed.add({2, {2}, {{1}}, false, Graph::Kind::Compute});
    mixed.add({1, {1}, {{0, 0}}});
    auto chain = mixed.compile({3});
    CHECK(chain && chain->sampleImports == std::vector<GraphImageSlice>{{0}} && chain->transitions == 7);
    CHECK(chain->steps[0].outputLayout() == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    CHECK(chain->steps[1].compute() && chain->steps[1].outputLayout() == VK_IMAGE_LAYOUT_GENERAL);
    CHECK(chain->steps[1].sampleBefore == std::vector<GraphImageSlice>{{1}});
    CHECK(chain->steps[2].sampleBefore == std::vector<GraphImageSlice>{{2}} && !chain->steps[2].compute());

    constexpr auto mask = VK_FORMAT_R32_SFLOAT;
    constexpr VkExtent2D full{1920, 1080};
    Graph allocation(8);
    for (size_t id : {0, 1, 2, 3, 4})
        CHECK(allocation.transientImage(id, full, mask));
    CHECK(!allocation.transientImage(0, full, mask));
    CHECK(!allocation.transientImage(8, full, mask));
    CHECK(!allocation.transientImage(7, {}, mask));
    CHECK(!allocation.transientImage(7, full, VK_FORMAT_D32_SFLOAT));
    CHECK(allocation.transientImage(5, {960, 540}, mask));
    CHECK(allocation.transientImage(6, full, VK_FORMAT_R16G16B16A16_SFLOAT));
    // Reversed declarations, overlapping endpoints, one dead target and two incompatible targets.
    allocation.add({7, {7}, {{6}}});
    for (size_t id : {6, 5, 3, 2, 1})
        allocation.add({int(id), {id}, {{id == 5 ? 3 : id - 1}}});
    allocation.add({0, {0}, {}});
    allocation.add({4, {4}, {}});
    auto packed = allocation.compile({7});
    CHECK(packed && packed->culled == 1 && packed->transients.size() == 4);
    CHECK(packed->transients[0].owner == 0 && packed->transients[0].alias == 2);
    CHECK(packed->transients[1].owner == 1 && packed->transients[1].alias == 3);
    CHECK(packed->transients[2].owner == 5 && packed->transients[2].alias == SIZE_MAX);
    CHECK(packed->transients[3].owner == 6 && packed->transients[3].alias == SIZE_MAX);
    CHECK(!allocation.compile({2, 7})); // Exported images survive beyond the plan.
    CHECK(graph.transientImage(0, full, mask) && !graph.compile({3})); // Imported.
    CHECK(allocation.describeImage(0, 2, 1) && !allocation.compile({7}));

    Graph delayed(3);
    CHECK(delayed.transientImage(0, full, mask) && delayed.transientImage(1, full, mask));
    delayed.add({0, {0}, {}, false, Graph::Kind::Graphics, {}, true});
    delayed.add({1, {1}, {}});
    delayed.add({2, {2}, {{1}}});
    auto published = delayed.compile({2});
    CHECK(published && published->intervals[0].last == 2 && published->transients.size() == 2);

    using Light = LightingGraph;
    CHECK(!Light::compile({Shading::Forward, PassMode::Forward}));
    CHECK(!Light::compile({Shading::Deferred, PassMode::Ray, true}));
    auto contacts = Light::compile({Shading::Compute, PassMode::Deferred, true});
    CHECK(contacts && contacts->steps.size() == 2 && contacts->sampleImports.size() == 4);
    CHECK(contacts->steps[0].compute() && !contacts->steps[1].compute());
    CHECK(contacts->steps[0].sampleAfter == std::vector<GraphImageSlice>{{Light::Lit}});
    CHECK(contacts->steps[1].predecessors == std::vector<size_t>{0});
    for (bool profile : {false, true})
    {
        auto shadows = Light::compile({Shading::Deferred, PassMode::Checkerboard, false, profile, full.width, full.height});
        CHECK(shadows && shadows->steps.size() == 5 && shadows->transitions == 13);
        CHECK(shadows->transients.size() == 1 && shadows->transients[0].owner == Light::Raw &&
              shadows->transients[0].alias == Light::Filtered);
        CHECK(shadows->intervals[Light::Raw].last == 2 && shadows->intervals[Light::Filtered].first == 3);
        const auto& steps = shadows->steps;
        CHECK(steps[0].pass.checkpoint && steps[0].sampleAfter.empty());
        CHECK(steps[1].updateStorage() && !steps[1].load() && steps[1].predecessors == std::vector<size_t>{0});
        CHECK(steps[1].outputLayout() == VK_IMAGE_LAYOUT_GENERAL && steps[1].sampleBefore.empty());
        CHECK(steps[1].sampleAfter == std::vector<GraphImageSlice>{{Light::Raw}});
        CHECK(steps[2].pass.checkpoint == profile && steps[2].sampleAfter.size() == size_t(profile));
        CHECK(steps[3].sampleBefore.size() == size_t(!profile) && shadows->intervals[Light::History].exported);
        CHECK(!steps[4].compute() && steps[4].sampleAfter == std::vector<GraphImageSlice>{{Light::HDR}});
    }
    using C = CullingGraph;
    const Graph::BufferScope read{C::read.stages, C::read.access}, write{C::write.stages, C::write.access};
    const Graph::BufferScope indirect{C::indirect.stages, C::indirect.access};
    const auto compute = Graph::Kind::Compute;
    Graph buffers(1, 2);
    // The second writer must wait for both readers, even when declared first.
    buffers.add({4, Graph::noImage, {}, false, compute, {{0, 2, write}}, true});
    buffers.add({1, Graph::noImage, {}, false, compute, {{0, 1, write}}});
    buffers.add({2, {0}, {}, false, Graph::Kind::Graphics, {{0, 1, indirect}}});
    buffers.add({3, Graph::noImage, {{0}}, false, compute, {{0, 1, read}}, true});
    buffers.add({5, Graph::noImage, {}, false, compute, {{1, 1, write}}});
    const auto order = buffers.compile({});
    CHECK(order && order->steps.size() == 4 && order->culled == 1 && order->transitions == 2);
    CHECK(order->bufferIntervals[0].first == 0 && order->bufferIntervals[0].last == 3);
    CHECK(order->bufferIntervals[1].first == SIZE_MAX && order->bufferBarriers == 3);
    const auto& overwrite = order->steps.back();
    CHECK(overwrite.pass.op == 4 && overwrite.predecessors.size() == 3);
    CHECK(overwrite.bufferBefore[0].src.stages == (read.stages | indirect.stages));
    CHECK(overwrite.bufferBefore[0].src.access == (write.access | read.access | indirect.access));
    CHECK(order->steps[1].bufferBefore[0].dst.access == VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    CHECK(order->steps[2].sampleBefore == std::vector<GraphImageSlice>{{0}});

    Graph imports(0, 1);
    imports.add({1, Graph::noImage, {}, false, compute, {{0, 0, read}}, true});
    CHECK(!imports.compile({}) && imports.importBuffer(0, write) && !imports.importBuffer(0));
    const auto importedPlan = imports.compile({});
    CHECK(importedPlan && importedPlan->bufferBarriers == 1);
    Graph unsupported(0, 1);
    unsupported.add({1, Graph::noImage, {}, false, compute, {{0, 1, {write.stages, VK_ACCESS_2_MEMORY_WRITE_BIT}}}, true});
    CHECK(!unsupported.compile({}));
    Graph shared(0, 1);
    CHECK(shared.importBuffer(0, write));
    shared.add({1, Graph::noImage, {}, false, compute, {{0, 0, read}}, true});
    shared.add({2, Graph::noImage, {}, false, compute, {{0, 0, read}}, true});
    auto readers = shared.compile({});
    CHECK(readers && readers->bufferBarriers == 1 && readers->steps[1].bufferBefore.empty());
    Graph hole(0, 1);
    hole.add({1, Graph::noImage, {}, false, compute, {{0, 2, write}}, true});
    CHECK(!hole.compile({}));
    Graph cycle(0, 2);
    cycle.add({1, Graph::noImage, {}, false, compute, {{0, 1, write}, {1, 1, read}}, true});
    cycle.add({2, Graph::noImage, {}, false, compute, {{1, 1, write}, {0, 1, read}}});
    CHECK(!cycle.compile({}));
    Graph twice(0, 1);
    twice.add({1, Graph::noImage, {}, false, compute, {{0, 1, write}}, true});
    twice.add({2, Graph::noImage, {}, false, compute, {{0, 1, write}}});
    CHECK(!twice.compile({}));

    auto mdi = C::compile({});
    CHECK(mdi && mdi->steps.size() == 3 && mdi->bufferBarriers == 2 && !mdi->transitions);
    auto hiz = C::compile({.bindless = true, .hiz = true});
    CHECK(hiz && hiz->steps.size() == 6 && hiz->steps.back().bufferBefore.size() == 2);
    CHECK(!C::compile({.task = true}));
    auto task = C::compile({.bindless = true, .temporal = true, .parents = true, .packed = true,
                            .mesh = true, .task = true, .triangleStats = true});
    CHECK(task && task->steps.size() == 9 && task->steps.back().bufferBefore.size() == 3);
    const auto& copy = task->steps[7].bufferBefore.front();
    CHECK(copy.slot == C::Gathered && copy.dst.access == VK_ACCESS_2_TRANSFER_READ_BIT);
    CHECK(copy.src.stages & VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT);
    CHECK(copy.src.stages & VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT);
    CHECK(copy.src.stages & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    CHECK(task->steps.back().bufferBefore.back().src.access == VK_ACCESS_2_TRANSFER_WRITE_BIT);
    CHECK(task->steps.back().bufferBefore.back().dst.access == VK_ACCESS_2_HOST_READ_BIT);

    using P = PyramidGraph;
    CHECK(!P::reduce(0));
    const auto pyramid = P::reduce(6);
    CHECK(pyramid && pyramid->steps.size() == 6 && pyramid->edges == 5);
    for (uint32_t mip = 1; mip < 6; ++mip)
    {
        const auto& step = pyramid->steps[mip];
        CHECK(step.sampleBefore.size() == 1 && step.sampleBefore[0].mip == mip - 1);
        CHECK(step.predecessors == std::vector<size_t>{mip - 1});
        CHECK(pyramid->slices.at({0, mip - 1, 0}).last == mip);
    }
    const auto faces = P::capture();
    CHECK(faces && faces->steps.size() == 6 && !faces->edges && faces->slices.size() == 6);
    CHECK(faces->steps.back().sampleAfter.size() == 6);

    Graph layers(2);
    CHECK(layers.describeImage(0, 3, 6));
    layers.add({1, {0, 1, {0, 2, 0, 3}}, {}});
    layers.add({2, {0, 1, {0, 2, 3, 3}}, {}});
    layers.add({3, {0, 1, {2, 1}}, {{0, 1, {1, 1, 2, 2}}}});
    layers.add({4, {1}, {{0, 1, {2, 1, 0, 1}}}});
    const auto array = layers.compile({1});
    CHECK(array && array->steps[2].predecessors.size() == 2 && array->steps[2].sampleBefore.size() == 2);
    Graph holeImage(1);
    CHECK(holeImage.describeImage(0, 2, 1));
    holeImage.add({1, {0, 1, {0, 1}}, {}});
    CHECK(!holeImage.compile({0}));
    holeImage.add({2, {0, 1, {1, 1}}, {{0, 1, {0, 2}}}});
    CHECK(!holeImage.compile({0})); // Overlapping feedback
    Graph beyond(1);
    beyond.add({1, {0, 1, {0, 1, 1, 1}}, {}});
    CHECK(!beyond.compile({0}));

    Graph bytes(0, 1);
    CHECK(bytes.describeBuffer(0, 128));
    bytes.add({3, Graph::noImage, {}, false, compute, {{0, 1, read, {16, 48}}}, true});
    bytes.add({1, Graph::noImage, {}, false, compute, {{0, 1, write, {0, 32}}}});
    bytes.add({2, Graph::noImage, {}, false, compute, {{0, 1, write, {32, 32}}}});
    bytes.add({4, Graph::noImage, {}, false, compute, {{0, 1, write, {64, VK_WHOLE_SIZE}}}});
    const auto joined = bytes.compile({});
    CHECK(joined && joined->culled == 1 && joined->steps.back().predecessors.size() == 2);
    CHECK(joined->bufferBarriers == 1 && joined->steps.back().bufferBefore[0].range == (GraphBufferRange{16, 48}));
    CHECK(joined->segments.at({0, 16}).last == 2);
    Graph invalidRange(0, 1);
    CHECK(invalidRange.describeBuffer(0, 8));
    invalidRange.add({1, Graph::noImage, {}, false, compute, {{0, 1, write, {4, 5}}}, true});
    CHECK(!invalidRange.compile({}));
    CHECK(!(GraphBufferRange{UINT64_MAX - 2, 5}).fits(UINT64_MAX));
    CHECK(!(GraphBufferRange{0, 0}).fits(128));
    auto ranged = C::compile({.bindless = true, .temporal = true, .mesh = true, .task = true, .ranges = true});
    CHECK(ranged && ranged->steps[2].bufferBefore.size() == 3);
    const auto& toCopy = ranged->steps[6].bufferBefore;
    CHECK(toCopy.size() == 1 && toCopy.front().range == C::counters);
    for (const auto& edge : ranged->steps[4].bufferBefore)
        CHECK(edge.slot != C::Gathered || edge.range != C::counters);
    constexpr auto storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    Graph pooled(0, 3);
    CHECK(!pooled.transientBuffer(0, VK_WHOLE_SIZE, storage));
    CHECK(!pooled.transientBuffer(0, 64, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));
    CHECK(pooled.transientBuffer(0, 64, storage) && pooled.transientBuffer(1, 32, storage));
    CHECK(!pooled.importBuffer(0) && !pooled.describeBuffer(0, 128));
    CHECK(pooled.transientBuffer(2, 128, storage));
    pooled.add({0, Graph::noImage, {}, false, compute, {{0, 1, write}}});
    pooled.add({1, Graph::noImage, {}, false, compute, {{0, 1, read, {32, 32}}, {1, 1, write}}, true});
    pooled.add({2, Graph::noImage, {}, false, compute, {{2, 1, write}}});
    const auto liveBuffers = pooled.compile({});
    CHECK(liveBuffers && liveBuffers->transientBuffers.size() == 2 && liveBuffers->culled == 1);
    const auto& requests = liveBuffers->transientBuffers;
    CHECK(requests[0].segments.size() == 2 && requests[0].segments[0].range.bytes == 32);
    // The second pass reads the upper half, so only the lower half can be recycled.
    VkMemoryRequirements req[]{{64, 16, 1}, {32, 128, 1}};
    auto layout = GraphBufferAllocation::pack(requests, req, true);
    CHECK(layout && layout->bytes == 64 && layout->offsets[1] == 0 && layout->handoffs.contains(1));
    CHECK(layout->handoffs.at(1).srcAccessMask == write.access);
    auto disjoint = GraphBufferAllocation::pack(requests, req, false);
    CHECK(disjoint && disjoint->offsets[1] == 128 && disjoint->bytes == 160 && disjoint->handoffs.empty());
    req[1].alignment = 0;
    CHECK(!GraphBufferAllocation::pack(requests, req, true));
    req[1].alignment = 128;
    req[0].size = UINT64_MAX - 32;
    CHECK(!GraphBufferAllocation::pack(requests, req, false));
    Graph mapped(0, 1);
    CHECK(mapped.transientBuffer(0, 32, storage));
    mapped.add({0, Graph::noImage, {}, false, compute, {{0, 1, write}}});
    mapped.add({1, Graph::noImage, {}, false, Graph::Kind::Host, {{0, 1, {C::host.stages, C::host.access}}}, true});
    CHECK(!mapped.compile({}));
    auto depth = C::compile({.bindless = true, .hiz = true}, {120, 80, 72});
    CHECK(depth && depth->transientBuffers.size() == 3);
    const VkMemoryRequirements sizes[]{{128, 64, 1}, {96, 64, 1}, {80, 16, 1}};
    auto slab = GraphBufferAllocation::pack(depth->transientBuffers, sizes, true);
    CHECK(slab && slab->offsets[0] == 0 && slab->offsets[1] == 128 && slab->offsets[2] == 0);
    CHECK(slab->bytes == 224 && slab->separate == 304 && slab->handoffs.size() == 1);
    CHECK(slab->handoffs.at(2).srcStageMask == (indirect.stages | write.stages));
    CHECK(slab->handoffs.at(2).dstAccessMask & write.access);
    using F = FrameGraph;
    using Stage = F::Stage;
    F::Key key{.culling = C::Key{.bindless = true, .hiz = true}, .sizes = {120, 80, 72},
               .lighting = {Shading::Compute, PassMode::Checkerboard, false, true, 640, 360},
               .bloom = Bloom::Lens, .levels = 4, .ssr = true, .gi = true, .sky = true,
               .exposure = true, .rain = true, .velocity = true, .resolve = true,
               .focus = true, .blur = true, .drops = true};
    auto lighting = LightingGraph::compile(key.lighting);
    auto lens = BloomGraph::compile(key.bloom);
    CHECK(lighting && lens);
    auto frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && !frame->culled && frame->steps.back().pass.op.stage == Stage::Drops);
    CHECK(frame->transients.size() == 1 && frame->transientBuffers.size() == 4);
    CHECK(frame->bufferIntervals[C::Gathered].last < frame->bufferIntervals[F::Histogram].first);
    CHECK(frame->steps[frame->bufferIntervals[F::Histogram].last].pass.op.stage == Stage::Exposure);
    const auto depends = [&](Stage consumer, Stage producer)
    {
        for (const auto& step : frame->steps)
            if (step.pass.op.stage == consumer)
                for (auto index : step.predecessors)
                    if (frame->steps[index].pass.op.stage == producer)
                        return true;
        return false;
    };
    CHECK(depends(Stage::Cull, Stage::MaxDepth) && depends(Stage::MinDepth, Stage::MaxDepth));
    CHECK(depends(Stage::Lighting, Stage::Cull) && depends(Stage::SSR, Stage::MinDepth));
    CHECK(depends(Stage::Rain, Stage::Histogram) && depends(Stage::Bloom, Stage::Exposure));
    CHECK(depends(Stage::Composite, Stage::Bloom) && depends(Stage::Composite, Stage::Exposure));
    size_t publications = 0;
    for (const auto& step : frame->steps)
        for (const auto& edge : step.bufferBefore)
            if (edge.slot == F::Meter)
            {
                CHECK((edge.dst.access & C::host.access) && (edge.dst.access & C::read.access));
                ++publications;
            }
    CHECK(publications == 1);
    using Layouts = GraphImageLayouts;
    using A = Layouts::Access;
    auto layouts = FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens);
    CHECK(layouts && layouts->steps.size() == frame->steps.size());
    CHECK(layouts->mipBarriers == 6 && layouts->inPlace >= 2); // Checkerboard fill and sky/rain depth.
    for (size_t i = 0; i < frame->steps.size(); ++i)
    {
        const auto [stage, index] = frame->steps[i].pass.op;
        const auto& before = layouts->steps[i].before;
        if (stage == Stage::Lighting && lighting->steps[index].pass.op == Light::Op::Fill)
        {
            CHECK(before.size() == 1 && before.front().slot == Light::Raw);
            CHECK(before.front().preserve && before.front().required(VK_IMAGE_LAYOUT_GENERAL));
        }
        if (stage == Stage::SSR)
        {
            CHECK(before.back().slot == FrameImageLayouts::trace && before.back().layout == VK_IMAGE_LAYOUT_GENERAL);
            CHECK(layouts->steps[i].after.size() == 1 && layouts->steps[i].after[0].slot == FrameImageLayouts::trace);
        }
        if (stage == Stage::MinDepth && index)
            CHECK(before.size() == 1 && before.front().publishMip == index - 1);
    }
    const Layouts::Uses sequence[]{{{0, A::Color}}, {{0, A::LoadColor}}, {{0, A::Sample}, {0, A::Sample}},
                                    {{0, A::Sample}}, {{0, A::Store}}, {{0, A::Update}}};
    auto compiledLayouts = Layouts::compile(1, sequence);
    CHECK(compiledLayouts && compiledLayouts->writes == 4 && compiledLayouts->reads == 2);
    const auto& periods = compiledLayouts->lifetimes.front().ranges;
    CHECK(periods.size() == 2 && periods[0].last == 3 && periods[1].first == 4 && periods[1].last == 5);

    // Air is used for GI first, then fully replaced after the AO read. A LOAD
    // instead of the second discard would keep the old contents live through AO.
    const auto scratchPlan = [](A second)
    {
        const Layouts::Uses uses[]{{{0, A::Color}}, {{0, A::Sample}}, {{1, A::Color}},
                                   {{1, A::Sample}}, {{0, second}}, {{0, A::Sample}}};
        return Layouts::compile(3, uses);
    };
    constexpr auto format = VK_FORMAT_R16G16B16A16_SFLOAT;
    Layouts::Request images[]{{0, {960, 540}, format}, {1, {480, 270}, format}, {2, {64, 64}, format}};
    const auto reuseAir = scratchPlan(A::Color);
    CHECK(reuseAir);
    auto blocks = Layouts::allocate(*reuseAir, images);
    CHECK(blocks && blocks->size() == 1 && blocks->front().images.size() == 2 && blocks->front().images[1].slot == 1);
    const auto retainedAir = scratchPlan(A::LoadColor);
    CHECK(retainedAir && Layouts::allocate(*retainedAir, images)->size() == 2);
    images[1].pinned = true;
    CHECK(Layouts::allocate(*reuseAir, images)->size() == 2);
    images[1] = {1, {480, 270}, format, false, true};
    CHECK(Layouts::allocate(*reuseAir, images)->size() == 2);
    images[1] = {1, {480, 270}, VK_FORMAT_R32_SFLOAT};
    CHECK(Layouts::allocate(*reuseAir, images)->size() == 2);
    images[1].format = format;
    const Layouts::Uses simultaneous[]{{{0, A::Color}}, {{0, A::Sample}, {1, A::Color}}};
    const auto overlap = Layouts::compile(3, simultaneous);
    CHECK(overlap && Layouts::allocate(*overlap, images)->size() == 2);
    const Layouts::Uses history[]{{{0, A::Sample}, {1, A::Color}}};
    const auto importedLayout = Layouts::compile(3, history);
    CHECK(importedLayout && !Layouts::allocate(*importedLayout, images));
    images[1].slot = 0;
    CHECK(!Layouts::allocate(*reuseAir, images));
    images[1].slot = 3;
    CHECK(!Layouts::allocate(*reuseAir, images));

    // A -> B -> C -> D -> A. The first image has a gap, then becomes live again.
    const Layouts::Uses sequence4[]{{{0, A::Color}}, {{0, A::Sample}}, {{1, A::Color}},
                                    {{1, A::Sample}}, {{2, A::Store}}, {{2, A::Sample}},
                                    {{3, A::Color}}, {{3, A::Sample}}, {{0, A::Color}}};
    const auto schedule4 = Layouts::compile(4, sequence4);
    CHECK(schedule4);
    Layouts::Request group4[]{{0, {128, 128}, format}, {1, {64, 64}, format},
                              {2, {32, 32}, format}, {3, {16, 16}, format}};
    const auto four = Layouts::allocate(*schedule4, group4);
    CHECK(four && four->size() == 1 && four->front().images.size() == 4);
    const auto twoPairs = Layouts::allocate(*schedule4, group4, false);
    CHECK(twoPairs && twoPairs->size() == 2 && twoPairs->back().images.size() == 2);
    group4[1].pinned = true;
    const auto three = Layouts::allocate(*schedule4, group4);
    CHECK(three && three->size() == 2 && three->front().images.size() == 3);
    CHECK(three->back().images.size() == 1 && three->back().images.front().slot == 1);
    // C overlaps B but not the owner A. Testing only the first member would corrupt B.
    group4[1].pinned = false;
    auto conflict4 = *schedule4;
    conflict4.lifetimes[1].ranges.front().last = 4;
    const auto separated = Layouts::allocate(conflict4, group4);
    CHECK(separated && separated->size() == 2 && separated->back().images.front().slot == 2);
    CHECK(separated->front().images.back().slot == 3);

    // In size order, first-fit merges the two ends of the path 0-2-3-1.
    // Leaving them separate permits two regions instead of three, even at touching endpoints.
    using Optimizer = GraphImageOptimizer;
    auto path = *schedule4;
    path.lifetimes[0].ranges = {{0, 1}};
    path.lifetimes[1].ranges = {{5, 6}};
    path.lifetimes[2].ranges = {{1, 3}};
    path.lifetimes[3].ranges = {{3, 5}};
    Optimizer::Requirements weights[4]{};
    for (size_t i = 0; i < 4; ++i)
        weights[i].single = weights[i].alias = {{100 - 10 * i, 1, 3}};

    auto greedy = Layouts::allocate(path, group4);
    CHECK(greedy && greedy->size() == 3);
    const auto limited = Optimizer::optimize(path, *greedy, weights, true, 1);
    CHECK(limited && limited->limited && limited->visited == 1 && limited->selected == 250 && greedy->size() == 3);
    const auto improved = Optimizer::optimize(path, *greedy, weights, true);
    CHECK(improved && !improved->limited && improved->first == 250 && improved->selected == 190);
    CHECK(greedy->size() == 2 && greedy->front().images.back().slot == 3 && greedy->back().images.back().slot == 2);
    CHECK(!Optimizer::optimize(path, *greedy, {}, true));

    // The full-size camera target can borrow the earlier render region only at a fixed scale.
    group4[0].display = true;
    auto domains = Layouts::allocate(*schedule4, group4);
    CHECK(domains && domains->size() == 2);
    auto optimized = Optimizer::optimize(*schedule4, *domains, weights, false);
    CHECK(optimized && optimized->selected == 190 && domains->size() == 2);
    optimized = Optimizer::optimize(*schedule4, *domains, weights, true);
    CHECK(optimized && optimized->selected == 100 && domains->front().images.size() == 4);
    group4[0].pinned = true;
    domains = Layouts::allocate(*schedule4, group4);
    CHECK(domains && Optimizer::optimize(*schedule4, *domains, weights, true) && domains->size() == 2);
    group4[0].pinned = false;
    domains = Layouts::allocate(*schedule4, group4);
    weights[0].alias.dedicated = true;
    CHECK(domains && Optimizer::optimize(*schedule4, *domains, weights, true) && domains->size() == 2);
    weights[0].alias.dedicated = false;
    weights[0].alias.requirements.memoryTypeBits = 4;
    CHECK(Optimizer::optimize(*schedule4, *domains, weights, true) && domains->size() == 2);
    weights[0].alias.requirements = {200, 1, 3};
    optimized = Optimizer::optimize(*schedule4, *domains, weights, true);
    CHECK(optimized && optimized->selected == 190 && domains->size() == 2);

    // Per-rank lower bounds combine the largest single image with the second
    // largest concurrent image. No branch is needed once the plan meets this bound.
    group4[0].display = false;
    auto optimal = Layouts::allocate(conflict4, group4);
    weights[0].alias = weights[0].single;
    CHECK(optimal);
    optimized = Optimizer::optimize(conflict4, *optimal, weights, true);
    CHECK(optimized && optimized->selected == 180 && optimized->visited == 1);

    // Every pair has a common type, but no type is shared by the entire group.
    group4[0].display = true;
    domains = Layouts::allocate(*schedule4, group4);
    weights[0].alias.requirements.memoryTypeBits = 3;
    weights[1].alias.requirements.memoryTypeBits = 5;
    weights[2].alias.requirements.memoryTypeBits = 6;
    weights[3].alias.requirements.memoryTypeBits = 7;
    CHECK(domains);
    optimized = Optimizer::optimize(*schedule4, *domains, weights, true);
    CHECK(optimized && optimized->selected == 180 && domains->size() == 2);

    // Cache lookup is by shape, not by position. Identical images still need distinct handles.
    using Cache = GraphImageCache;
    Optimizer::Requirements cachedSizes[4]{};
    for (size_t i = 0; i < 4; ++i)
        cachedSizes[i].single = cachedSizes[i].alias = {{128ull >> i, 16, 2}};
    const Layouts::Request large{0, {128, 128}, format}, small{1, {64, 64}, format},
                           tiny{2, {32, 32}, format}, sameSize{3, {64, 64}, format};
    Cache::Region cached[]{{128, 16, 1, false, false, {{large.extent, format}, {small.extent, format}}},
                           {128, 0, 1, false, false, {{large.extent, format}}}};
    auto assignment = Cache::assign({{{large}}, {{small}}}, cachedSizes, cached);
    CHECK(assignment[0].region == 1 && assignment[1].region == 0 && assignment[1].views[0] == 1);
    assignment = Cache::assign({{{large}}, {{small}}, {{sameSize}}}, cachedSizes, cached);
    CHECK(assignment[2].region == SIZE_MAX);
    CHECK(Cache::assign({{{large, small, sameSize}}}, cachedSizes, cached)[0].region == SIZE_MAX);
    cached[0].extend = true;
    cached[0].views.push_back({small.extent, format});
    assignment = Cache::assign({{{small, tiny, sameSize}}}, cachedSizes, cached);
    CHECK(assignment[0].missing == 1 && assignment[0].views == std::vector<size_t>({1, SIZE_MAX, 2}));
    // A cheaper local choice for the second group would displace a complete match.
    auto alternatives = std::vector<Cache::Region>{cached[0], cached[1]};
    alternatives[1].views[0].extent = small.extent;
    alternatives[1].extend = true;
    assignment = Cache::assign({{{large}}, {{small}}}, cachedSizes, alternatives);
    CHECK(assignment[0].region == 0 && assignment[1].region == 1 && !assignment[0].missing);
    cached[0].display = true;
    CHECK(Cache::assign({{{tiny}}}, cachedSizes, cached)[0].region == SIZE_MAX);
    CHECK(!cached[0].accepts({{129, 16, 2}}) && !cached[0].accepts({{64, 32, 2}}));
    CHECK(!cached[0].accepts({{64, 16, 1}}) && !cached[0].accepts({{64, 16, 2}, false, true}));

    // Freeing the largest heap requires passing over an otherwise exact match.
    Cache::Region pressure[]{{128, 0, 1, false, false, {{large.extent, format}}, 0, 256},
                             {128, 0, 1, false, true, {{tiny.extent, format}}, 0, 256},
                             {64, 0, 1, false, false, {{small.extent, format}}, 1, 512}};
    assignment = Cache::assign({{{large}}, {{small}}}, cachedSizes, pressure);
    CHECK(assignment[1].region == 2);
    assignment = Cache::assign({{{large}}, {{small}}}, cachedSizes, pressure, 256);
    CHECK(assignment[0].region == 0 && assignment[1].region == 1 && assignment[1].missing == 1);
    pressure[1].extend = false;
    assignment = Cache::assign({{{large}}, {{small}}}, cachedSizes, pressure, 1);
    CHECK(assignment[0].region == 0 && assignment[1].region == 2);

    // The automatic cap reserves driver headroom, without subtracting resident heaps twice.
    using Budget = GraphImageBudget;
    const auto imageBudget = [](std::string_view value)
    {
        return GraphMemoryBudget::parse(value, GraphMemoryBudget::imageLimit);
    };
    const auto buffersBudget = GraphMemoryBudget::parse("", GraphMemoryBudget::bufferLimit);
    CHECK(buffersBudget && buffersBudget->automatic && buffersBudget->limit(0, 0, 0) == 8 * GraphMemoryBudget::MiB);
    CHECK(buffersBudget->limit(1000, 950, 100) == 50 && buffersBudget->limit(1000, 950, 20) == 0);
    const auto automatic = imageBudget("auto");
    CHECK(automatic && automatic->automatic && automatic->limit(0, 0, 0) == 64 * GraphMemoryBudget::MiB);
    CHECK(automatic->limit(1000, 980, 100) == 20 && automatic->limit(1000, 950, 30) == 0);
    CHECK(automatic->limit(1000, 10, 200) == 900);
    CHECK(imageBudget("") && imageBudget("off")->limit(1000, 999, 0) == UINT64_MAX);
    const auto fixedBudget = imageBudget("16");
    CHECK(fixedBudget && fixedBudget->limit(1000, 980, 100) == 16 * GraphMemoryBudget::MiB);
    for (const auto* invalid : {"0", "-1", "1.5", "16MiB", "17592186044416", "unknown"})
        CHECK(!imageBudget(invalid));

    // A single driver reading accounts for both pools exactly once. Automatic
    // pools can grow beyond their former caps, never beyond the shared total.
    using Manager = GraphMemoryManager;
    using Victim = Manager::Pool;
    constexpr auto mib = GraphMemoryBudget::MiB;
    Manager memoryManager;
    memoryManager.sample(0, 0, {});
    CHECK(memoryManager.limit == 72 * mib);
    CHECK(!memoryManager.pressure({68 * mib, 4 * mib}));
    CHECK(!memoryManager.pressure({48 * mib, 24 * mib}));
    CHECK(memoryManager.pressure({65 * mib, 8 * mib}));
    memoryManager.sample(1000, 970, {100, 50});
    CHECK(memoryManager.limit == 80);
    CHECK(memoryManager.ceilings({60, 10}).images == 70 && memoryManager.ceilings({60, 10}).buffers == 20);
    CHECK(memoryManager.next({65, 20}, 4, 3) == Victim::Buffers);
    CHECK(memoryManager.next({65, 20}, 3, 4) == Victim::Images);
    CHECK(memoryManager.next({65, 20}, UINT64_MAX, 5) == Victim::Buffers);
    CHECK(memoryManager.next({65, 20}, UINT64_MAX, UINT64_MAX) == Victim::None);
    CHECK(memoryManager.next({60, 20}, 1, 2) == Victim::None);
    memoryManager.sample(1000, 990, {50, 20});
    CHECK(memoryManager.limit == 0 && memoryManager.ceilings({5, 6}).buffers == 0);

    // Independent overrides retain priority even when aggregate pressure changes.
    memoryManager.graph = {100, false};
    memoryManager.buffers = {30, false};
    memoryManager.sample(100, 100, {});
    CHECK(memoryManager.limit == 100);
    CHECK(memoryManager.next({60, 40}, 1, 2) == Victim::Buffers);
    CHECK(memoryManager.next({90, 30}, 4, 1) == Victim::Images);
    memoryManager.images = {UINT64_MAX, false};
    memoryManager.sample(0, 0, {});
    CHECK(memoryManager.next({90, 30}, 4, 1) == Victim::None);
    memoryManager.graph = {UINT64_MAX, false};
    memoryManager.images = {64 * mib};
    memoryManager.sample(0, 0, {});
    CHECK(memoryManager.next({65 * mib, 0}, 4, UINT64_MAX) == Victim::Images);
    CHECK(memoryManager.next({64 * mib, 30}, 4, 1) == Victim::None);

    // A block ID is unique within a pool, even when heap or frame slots repeat.
    {
        using Profiler = GraphMemoryProfiler;
        using State = Profiler::State;
        Profiler profiler;
        Profiler::Map map{{Victim::Images, 1, 200, State::Active, 1, 3},
                          {Victim::Buffers, 1, 100, State::Active, 0, 1}};
        const auto capture = [&](uint64_t number)
        {
            profiler.sample(number, {{200, 100}, {200, 100}, 500}, [&](auto& blocks) { blocks = map; });
        };
        capture(1);
        capture(2);
        CHECK(profiler.totals().maps == 1 && profiler.latest().blocks == profiler.at(0).blocks);
        CHECK(profiler.at(0).added == 300 && profiler.latest().added == 0);
        map[0].state = State::Pending;
        capture(3);
        CHECK(profiler.events().back().action == Profiler::Action::Cache);
        map[0].state = State::Cached;
        capture(4);
        CHECK(profiler.events().size() == 3 && profiler.at(2).blocks->front().state == State::Pending);
        map[0].state = State::Active;
        capture(5);
        CHECK(profiler.totals().reuses == 1);
        const auto frozen = profiler;
        map[0].id = 2;
        map[1].id = 2;
        capture(6);
        CHECK(profiler.latest().evicted == 300 && profiler.latest().added == 300);
        CHECK(profiler.totals().allocations == 4 && profiler.totals().evictions == 2);
        profiler.resetImages();
        map[0].id = 3;
        capture(7);
        CHECK(profiler.totals().reset == 200 && !profiler.latest().evicted);
        for (size_t i = 8; i <= Profiler::capacity + 8; ++i)
        {
            map[1].id = i;
            capture(i);
        }
        CHECK(profiler.size() == Profiler::capacity && profiler.at(0).number == 9);
        CHECK(profiler.latest().number == Profiler::capacity + 8 && profiler.events().size() == Profiler::eventCapacity);
        CHECK(profiler.totals().allocated - profiler.totals().evicted - profiler.totals().reset == 300);
        CHECK(frozen.size() == 5 && frozen.latest().blocks->front().id == 1 && frozen.totals().peak == 300);
    }

    {
        using Capture = GraphMemoryCapture;
        using Profile = GraphMemoryProfiler;
        using State = Profile::State;
        Profile::Map first{{Victim::Images, 1, 200, State::Active, 1, 3},
                           {Victim::Buffers, 1, 100, State::Active, 0, 1}};
        Profile::Map second{{Victim::Images, 1, 200, State::Cached, 1, 3},
                            {Victim::Images, 2, 300, State::Active, 2, 1},
                            {Victim::Buffers, 2, 100, State::Active, 0, 1}};
        const Profile::Bindings views{{0, 0, 120, "DOF far", 0, 4, "Bokeh", "DOF resolve"},
                                      {0, 40, 100, "Bloom 1", 5, 6, "Downsample", "Upsample"},
                                      {0, 40, 100, "Bloom 1", 7, 8, "Downsample", "Composite"}};
        first.front().owners = second.front().owners = std::make_shared<const Profile::Bindings>(views);
        second[1].layout = std::make_shared<const GraphHeapLayout>(GraphHeapLayout{{0, 300, 32}});
        second[1].owners = std::make_shared<const Profile::Bindings>(Profile::Bindings{
            {0, 0, 220, "Shared", 1, 2, "Write", "Read"}});
        GraphMemoryContext scene{1920, 1080, 2, "mdi", "deferred", "gtao", "lens", 7};
        Capture a{17, {1, {{200, 100}, {200, 100}, 500}, std::make_shared<Profile::Map>(first), 300, 0, scene}};
        Capture b{17, {2, {{500, 100}, {300, 100}, 500, 100, 1}, std::make_shared<Profile::Map>(second), 400, 100, scene}};
        // The middle 80 bytes have two distinct owners and three lifetimes.
        // The remaining 60 bytes have no binding. Identical offsets in two
        // dedicated allocations must never be treated as an alias.
        GraphMemoryAttribution report;
        Profile::Map separate{{Victim::Buffers, 2, 100, State::Active, 0, 2}};
        separate[0].owners = std::make_shared<const Profile::Bindings>(Profile::Bindings{
            {0, 0, 50, "Commands", 0, 1, "Cull", "Draw"}, {1, 0, 50, "Histogram", 1, 2, "Meter", "Expose"}});
        report.update(a.frame.blocks, std::make_shared<Profile::Map>(separate));
        VkDeviceSize totalA{}, totalB{}, shared{}, unused{}, unknown{};
        for (const auto& row : report.rows)
        {
            totalA += row.a.bytes;
            totalB += row.b.bytes;
            if (!row.key.known)
                unknown += row.a.bytes;
            else if (row.key.names.empty())
                unused += row.a.bytes;
            else if (row.key.names.size() > 1)
            {
                shared += row.a.bytes;
                CHECK(row.b.bytes == 0 && row.a.slices.front().bindings.size() == 3);
            }
        }
        CHECK(totalA == 300 && totalB == 100 && shared == 80 && unused == 60 && unknown == 100);
        report.update(report.left, report.right, true);
        CHECK(std::ranges::any_of(report.rows, [](const auto& row)
        {
            return row.a.bytes == 80 && row.key.names == std::vector<std::string_view>{"Bokeh", "Downsample"};
        }));
        GraphHeapAnalysis analysis;
        analysis.update(report.right); // v2 dedicated buffers have no individual allocation sizes.
        CHECK(analysis.rows.size() == 1 && analysis.rows.front().spans.empty() && analysis.totals.covered == 100);
        separate.front().layout = std::make_shared<const GraphHeapLayout>(GraphHeapLayout{{0, 52, 4}, {0, 48, 4}});
        separate.front().owners = std::make_shared<const Profile::Bindings>(Profile::Bindings{
            {0, 0, 30, "Commands", 0, 1, "Cull", "Draw"}, {0, 20, 20, "Histogram", 3, 4, "Meter", "Expose"},
            {1, 8, 40, "Other", 0, 1, "Cull", "Draw"}});
        analysis.update(std::make_shared<Profile::Map>(separate));
        CHECK(analysis.rows.size() == 2 && analysis.rows.front().largest == 12 && analysis.rows.back().largest == 8);
        CHECK(analysis.totals.active == 100 && analysis.totals.covered == 80 && analysis.totals.unused == 20);
        CHECK(!analysis.totals.repack && analysis.rows.front().fragmentation() == 0);

        // [0,32) is idle. Two views share [32,56), followed by slack,
        // alignment padding and [80,96). Rebuilding still needs 8 B of alignment.
        Profile::Map heaps{{Victim::Images, 1, 96, State::Active, 1, 3}};
        heaps[0].layout = std::make_shared<const GraphHeapLayout>(GraphHeapLayout{
            {0, 32, 16}, {32, 40, 16}, {80, 16, 16}});
        heaps[0].owners = std::make_shared<const Profile::Bindings>(Profile::Bindings{
            {0, 32, 24, "Big", 0, 1, "Write", "Read"}, {0, 32, 8, "Small", 2, 3, "Write", "Read"},
            {0, 80, 16, "Last", 0, 3, "First", "Last"}});
        analysis.update(std::make_shared<Profile::Map>(heaps));
        const auto& heap = analysis.rows.front();
        CHECK(heap.covered == 40 && heap.unused() == 56 && heap.gaps == 2 && heap.largest == 32);
        CHECK(heap.fragmentation() > 42 && heap.fragmentation() < 43 && heap.repack == 48);
        CHECK(analysis.totals.idleRegions == 32 && analysis.totals.slack == 16 && analysis.totals.padding == 8);
        heaps[0].state = State::Pending;
        heaps.push_back(second.front());
        heaps.push_back(first.back());
        analysis.update(std::make_shared<Profile::Map>(heaps));
        CHECK(analysis.totals.pending == 96 && analysis.totals.cached == 200 && analysis.totals.unknown == 100);
        CHECK(!analysis.totals.unused && !analysis.totals.repack);
        analysis.update(nullptr);
        CHECK(analysis.rows.empty() && !analysis.totals.active);

        Profile profiler;
        profiler.sample(1, a.frame.stats, [&](auto& blocks) { blocks = first; });
        profiler.sample(2, b.frame.stats, [&](auto& blocks)
        {
            blocks = second;
            blocks.front().owners.reset();
        });
        CHECK(profiler.latest().blocks->front().owners == first.front().owners);
        auto rebound = second;
        auto newViews = views;
        newViews[0].beginPass = "Other pass";
        rebound[0].owners = std::make_shared<const Profile::Bindings>(newViews);
        profiler.sample(3, b.frame.stats, [&](auto& blocks) { blocks = rebound; });
        CHECK(profiler.at(1).blocks != profiler.at(2).blocks && profiler.at(2).added == 0);
        CHECK(profiler.at(1).blocks->front().owners->front().beginPass == "Bokeh");

        CHECK(a.compare(a).rows.empty());
        const auto diff = a.compare(b);
        CHECK(diff.identities && diff.rows.size() == 4 && diff.rows.front().delta() == 300);
        int64_t net{};
        for (const auto& row : diff.rows)
            net += row.delta();
        CHECK(net == 300 && b.compare(a).rows.front().delta() == -300);
        // A new launch may assign the same IDs to unrelated blocks.
        b.session = 18;
        const auto foreign = a.compare(b);
        CHECK(!foreign.identities && foreign.rows.size() == 3);
        CHECK(std::ranges::all_of(foreign.rows, [](const auto& row) { return row.key().pool == Victim::Images; }));
        auto unchanged = a;
        unchanged.session = 18;
        first.back().id = 999;
        unchanged.frame.blocks = std::make_shared<Profile::Map>(first);
        CHECK(a.compare(unchanged).rows.empty());

        std::error_code ec;
        const auto folder = std::filesystem::temp_directory_path(ec);
        CHECK(!ec);
        auto file = folder / ("Bistro capture " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".rgmem");
        CHECK(b.save(file) && !a.save(file));
        const auto loaded = Capture::load(file);
        CHECK(loaded && loaded->session == b.session && loaded->frame.number == b.frame.number &&
              loaded->frame.context == scene && loaded->frame.stats == b.frame.stats &&
              *loaded->frame.blocks == second && loaded->frame.added == 400 && loaded->frame.evicted == 100);
        std::ofstream(file, std::ios::app) << "extra";
        CHECK(!Capture::load(file));
        std::ofstream(file) << "BistroGraphMemory 1 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 1 image 1 1 active 1 1";
        const auto legacy = Capture::load(file);
        CHECK(legacy && !legacy->frame.blocks->front().owners);
        std::ofstream(file) << "BistroGraphMemory 2 frame 1 1 1 1 1 scene a b c d 0 memory 5 3 0 3 0 0 0 0 0 blocks 1 image 1 3 active 1 1 1 binding 0 1 1 0 1 a b c";
        const auto v2 = Capture::load(file);
        CHECK(v2 && !v2->frame.blocks->front().layout);
        analysis.update(v2->frame.blocks);
        CHECK(analysis.totals.covered == 1 && analysis.rows.front().gaps == 2 && !analysis.totals.projected);
        for (const auto* data : {"BistroGraphMemory 4\n",
                                 "BistroGraphMemory 3 frame 1 1 1 1 1 scene a b c d 0 memory 5 4 0 4 0 0 0 0 0 blocks 1 image 1 4 active 1 2 0 2 region 0 3 1 region 2 2 1",
                                 "BistroGraphMemory 3 frame 1 1 1 1 1 scene a b c d 0 memory 5 4 0 4 0 0 0 0 0 blocks 1 image 1 4 active 1 1 0 1 region 1 3 2",
                                 "BistroGraphMemory 3 frame 1 1 1 1 1 scene a b c d 0 memory 5 4 0 4 0 0 0 0 0 blocks 1 image 1 4 active 1 1 1 1 region 0 2 1 binding 0 0 3 0 0 a b c",
                                 "BistroGraphMemory 3 frame 1 1 1 1 1 scene a b c d 0 memory 5 0 4 0 4 0 0 0 0 blocks 1 buffer 1 4 active 0 2 1 2 region 0 1 1 region 0 3 1 binding 0 0 2 0 1 a b c",
                                 "BistroGraphMemory 2 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 1 image 1 1 active 1 1 1 binding 0 1 1 0 1 a b c",
                                 "BistroGraphMemory 2 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 1 image 1 1 active 1 1 1 binding 0 0 1 1 0 a b c",
                                 "BistroGraphMemory 2 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 1 image 1 1 active 1 1 999", "BistroGraphMemory 1\nframe 1 1 1 1 1\n",
                                 "BistroGraphMemory 1 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 9000",
                                 "BistroGraphMemory 1 frame 1 1 1 1 1 scene a b c d 0 memory 5 1 0 1 0 0 0 0 0 blocks 1 image 1 2 active 1 1",
                                 "BistroGraphMemory 1 frame 1 1 1 1 1 scene a b c d 0 memory 5 2 0 2 0 0 0 0 0 blocks 2 image 1 1 active 1 1 image 1 1 active 2 1"})
        {
            std::ofstream(file) << data;
            CHECK(!Capture::load(file));
        }
        CHECK(std::filesystem::remove(file, ec) && !ec);
        CHECK(!Capture::load(file));
    }

    // Slot 0 has retired. The second heap is still in flight on slot 1.
    Budget timeline;
    CHECK(timeline.record(0) == 1 && timeline.record(1) == 2);
    Budget::Entry resident[]{{4, 20, 2}, {7, 10, 1}, {9, 40, 3}};
    CHECK(timeline.victims(resident, 70).empty());
    timeline.complete(0);
    CHECK(timeline.record(0) == 3);
    const auto ready = timeline.victims(resident, 70);
    CHECK(ready.size() == 1 && ready.front().heap == 7);
    timeline.complete(1);
    CHECK(timeline.victims(resident, 0).empty());
    const auto oldest = timeline.victims(resident, 10);
    CHECK(oldest.size() == 1 && oldest.front().heap == 7);
    const auto both = timeline.victims(resident, 11);
    CHECK(both.size() == 2 && both.back().heap == 4);
    timeline.complete(0);
    // Even after the last fence, the current plan must survive unchanged.
    CHECK(timeline.completed == 3 && timeline.victims(resident, UINT64_MAX).size() == 2);
    timeline.drain();
    timeline.complete(1);
    CHECK(timeline.completed == 3 && timeline.record(0) == 4);
    timeline = {};
    timeline.complete(1);
    CHECK(!timeline.issued && !timeline.completed);
    CHECK(timeline.record(0) == 1);
    timeline.complete(0);
    CHECK(timeline.victims(resident, 70).empty());

    // Place strict alignments first. Only the common device-local memory types survive.
    using Heap = GraphImageHeap;
    Heap::Region regions[]{{{7, 4, 3}}, {{17, 16, 5}}, {{9, 8, 2}}, {{8, 8, 1}, true},
                           {{8, 8, 1}, false, true}};
    auto heaps = Heap::pack(regions, true);
    CHECK(heaps && heaps->size() == 4);
    const auto& firstHeap = heaps->front();
    CHECK(firstHeap.requirements.size == 27 && firstHeap.requirements.alignment == 16);
    CHECK(firstHeap.requirements.memoryTypeBits == 1 && firstHeap.padding == 3);
    CHECK(firstHeap.placements.size() == 2 && firstHeap.placements[0].region == 1 && firstHeap.placements[0].offset == 0);
    CHECK(firstHeap.placements[1].region == 0 && firstHeap.placements[1].offset == 20);
    CHECK(heaps->back().dedicated && heaps->back().placements.size() == 1);
    CHECK(Heap::pack(regions, false)->size() == 5 && Heap::pack({}, true)->empty());
    regions[0].requirements.alignment = 3;
    CHECK(!Heap::pack(regions, true));
    regions[0].requirements = {UINT64_MAX, 16, 1};
    CHECK(!Heap::pack(regions, true));
    regions[0].requirements = {16, 16, 0};
    CHECK(!Heap::pack(regions, true));

    const auto& boundaries = compiledLayouts->steps;
    CHECK(boundaries[0].after.empty() && boundaries[1].before[0].required(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL));
    CHECK(boundaries[2].before.size() == 1 && boundaries[3].before.empty());
    CHECK(!boundaries[2].before[0].required(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
    CHECK(boundaries.back().after.size() == 1 && boundaries.back().after[0].layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const Layouts::Uses conflict[]{{{0, A::Sample}, {0, A::Store}}};
    const Layouts::Uses gap[]{{{0, A::Reduce}}, {{0, A::Reduce, 2}}};
    CHECK(!Layouts::compile(1, conflict) && !Layouts::compile(1, gap) && !Layouts::compile(0, sequence));
    key.spd = true;
    frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && depends(Stage::Cull, Stage::MaxDepth) && !depends(Stage::MinDepth, Stage::MaxDepth));
    layouts = FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens);
    CHECK(layouts && layouts->mipBarriers == 3);
    // One schedule covers history, optional training captures and the half-resolution scratch slots.
    key.effects = {.expanded = true, .temporalSSR = true, .keepTrace = true, .reference = true,
                   .gtao = true, .temporalAO = true, .sharedAO = true};
    frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && !frame->culled && depends(Stage::SSRTemporal, Stage::SSRTrace));
    CHECK(depends(Stage::SSRSpatial, Stage::SSRTemporal) && depends(Stage::SSRSpatial, Stage::SSRReference));
    CHECK(depends(Stage::SSRSpatial, Stage::SSRTrace) && depends(Stage::GIResolve, Stage::SSRSpatial));
    CHECK(depends(Stage::GIFilter, Stage::GITrace) && depends(Stage::GIResolve, Stage::GIFilter));
    CHECK(depends(Stage::AOTrace, Stage::GIResolve) && depends(Stage::AOTemporal, Stage::AOTrace));
    CHECK(depends(Stage::Air, Stage::AOTemporal) && depends(Stage::Bloom, Stage::GIFilter));
    layouts = FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens);
    CHECK(layouts && layouts->steps.size() == frame->steps.size());
    for (size_t i = 0; i < frame->steps.size(); ++i)
    {
        const auto& step = frame->steps[i];
        const auto stage = step.pass.op.stage;
        if (stage == Stage::Air)
            CHECK(step.pass.output.number == 3 && !step.load());
        if (stage == Stage::Bloom && !step.pass.op.index)
            CHECK(step.pass.output.number == 2 && !step.load());
        if (stage == Stage::SSRSpatial)
        {
            CHECK(layouts->steps[i].before.back().slot == F::Receiver);
            CHECK(layouts->steps[i].after.size() == 1 && layouts->steps[i].after[0].slot == F::Receiver);
        }
    }
    key.effects = {.expanded = true, .temporalGI = true, .bounceOnly = true, .gtao = true};
    frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && !frame->culled && depends(Stage::Air, Stage::AOTrace));
    CHECK(depends(Stage::GIResolve, Stage::SSRTrace) && depends(Stage::GIResolve, Stage::GIFilter));
    CHECK(frame->intervals[F::PreviousGI].first != SIZE_MAX && frame->intervals[F::PreviousAO].first == SIZE_MAX);
    CHECK(frame->intervals[F::Trace].first == SIZE_MAX && frame->intervals[F::SSRHistory].first == SIZE_MAX);
    CHECK(FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens));
    key.camera = {.expanded = true, .motionTest = true};
    frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && !frame->culled && depends(Stage::MotionTest, Stage::Velocity));
    CHECK(depends(Stage::Resolve, Stage::MotionTest) && depends(Stage::FocusPrefilter, Stage::Resolve));
    CHECK(depends(Stage::Bokeh, Stage::FocusPrefilter) && depends(Stage::Focus, Stage::Bokeh));
    CHECK(depends(Stage::Focus, Stage::Exposure) && depends(Stage::Blur, Stage::Exposure));
    CHECK(depends(Stage::MotionNeighbors, Stage::MotionTiles) && depends(Stage::Blur, Stage::MotionNeighbors));
    CHECK(depends(Stage::Blur, Stage::Focus) && depends(Stage::Drops, Stage::Blur));
    CHECK(frame->intervals[F::PreviousTAA].first != SIZE_MAX && frame->intervals[F::Composite].exported);
    layouts = FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens);
    CHECK(layouts);
    for (size_t i = 0; i < frame->steps.size(); ++i)
    {
        const auto& step = frame->steps[i];
        const auto stage = step.pass.op.stage;
        if (stage == Stage::MotionTest)
        {
            CHECK(step.load() && step.pass.output.image == Light::HDR);
            const auto& before = layouts->steps[i].before;
            CHECK(before.size() >= 2 && before.back().preserve && before[before.size() - 2].preserve);
        }
        if (stage == Stage::Bokeh)
            CHECK(!step.load() && step.pass.output.image == F::Air && !step.pass.checkpoint);
        if (stage == Stage::MotionTiles)
            CHECK(!step.load() && step.pass.output.image == F::Glow + 2 && !step.pass.checkpoint);
    }
    for (bool scaled : {false, true})
    {
        key.camera = {.expanded = true, .tsr = true, .scaled = scaled};
        frame = F::compile(key, *depth, *lighting, *lens);
        CHECK(frame && !frame->culled && depends(Stage::Reconstruct, Stage::Velocity));
        CHECK(depends(Stage::MotionTiles, Stage::Reconstruct) && depends(Stage::FocusPrefilter, Stage::Reconstruct));
        CHECK(frame->intervals[scaled ? F::Display : F::Composite].exported);
        CHECK(frame->intervals[F::Scratch].first != SIZE_MAX && frame->intervals[F::Packed].first != SIZE_MAX);
        CHECK(FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens));
    }
    key.focus = false;
    frame = F::compile(key, *depth, *lighting, *lens);
    CHECK(frame && frame->intervals[F::DisplayMotion].exported && depends(Stage::Drops, Stage::Blur));
    CHECK(FrameImageLayouts::compile(key, *frame, *depth, *lighting, *lens));
    key.camera.tsr = false;
    CHECK(!F::compile(key, *depth, *lighting, *lens)); // Scaled output requires reconstruction.
    key.camera = {};
    key.effects.sharedAO = true;
    CHECK(!F::compile(key, *depth, *lighting, *lens));
    auto direct = F::compile({.sky = true, .exposure = true}, {}, {}, *BloomGraph::compile(Bloom::Classic));
    CHECK(direct && !direct->culled && direct->transientBuffers.empty());
    CHECK(direct->steps.front().pass.op.stage == Stage::Direct && direct->steps.back().pass.op.stage == Stage::Composite);
    const auto classic = BloomGraph::compile(Bloom::Classic);
    F::Key debug{.lighting = {Shading::Deferred, PassMode::Deferred, true, false}, .levels = 3,
                 .ssr = true, .surfaceData = true,
                 .effects = {.expanded = true, .temporalSSR = true, .gtao = true, .temporalAO = true},
                 .output = F::Output::Air};
    const auto deferred = LightingGraph::compile(debug.lighting);
    CHECK(classic && deferred);
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && frame->skipped.size() == 12 && frame->steps.size() == 5);
    CHECK(depends(Stage::Composite, Stage::Air) && depends(Stage::Air, Stage::AOTemporal));
    CHECK(frame->intervals[F::PreviousSSR].first == SIZE_MAX && frame->intervals[F::Glow].first == SIZE_MAX);
    CHECK(FrameImageLayouts::compile(debug, *frame, {}, *deferred, *classic));
    PassLayout timing{.mode = PassMode::Deferred, .ssr = true, .temporalSSR = true,
                      .gtao = true, .temporalAO = true, .contacts = true};
    F::applyCulling(timing, *frame, *deferred);
    CHECK(timing.skipLighting && timing.skipBloom && !timing.skipAir && !timing.contacts && !timing.ssr);
    PassTimings measurements;
    CHECK(measurements.add(std::vector<double>(timing.intervals(), 1.), timing));
    CHECK(measurements.total() == double(timing.intervals()));
    debug.pins.ssr = true;
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && frame->culled == 4 && depends(Stage::SSRSpatial, Stage::SSRTemporal));
    debug.pins = {.bloom = true};
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && !frame->culled);
    debug.pins = {};
    debug.output = F::Output::Contacts;
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && frame->steps.size() == 4 && depends(Stage::Composite, Stage::Lighting));
    debug.output = F::Output::Surface;
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && frame->steps.size() == 2 && depends(Stage::Composite, Stage::Direct));
    debug.effects.keepTrace = debug.effects.reference = true;
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && depends(Stage::SSRSpatial, Stage::SSRReference));
    debug.effects = {.expanded = true, .temporalSSR = true, .bounceOnly = true};
    debug.gi = true;
    debug.output = F::Output::Color;
    frame = F::compile(debug, {}, *deferred, *classic);
    CHECK(frame && !depends(Stage::GIResolve, Stage::SSRSpatial) && depends(Stage::Composite, Stage::GIResolve));
    CHECK(frame->intervals[F::Trace].first == SIZE_MAX && frame->intervals[F::Glow].first != SIZE_MAX);
    std::puts("Image slices, byte ranges, transient allocation and unified frame graph checks passed");
}
