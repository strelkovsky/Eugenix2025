#include "GfxBenchmark/BloomGraph.h"
#include "GfxBenchmark/LightingGraph.h"
#include "GfxBenchmark/CullingGraph.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Tutorial::Bistro;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    using Graph = RenderGraphCompiler<int>;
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
    CHECK(plan->steps[1].sampleBefore == std::vector<size_t>{1});
    CHECK(plan->steps[2].load() && plan->steps[2].predecessors.size() == 2);
    CHECK(plan->steps[3].sampleBefore == std::vector<size_t>({1, 2}));
    CHECK(plan->steps[3].sampleAfter == std::vector<size_t>{3});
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
    CHECK(chain && chain->sampleImports == std::vector<size_t>{0} && chain->transitions == 7);
    CHECK(chain->steps[0].outputLayout() == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    CHECK(chain->steps[1].compute() && chain->steps[1].outputLayout() == VK_IMAGE_LAYOUT_GENERAL);
    CHECK(chain->steps[1].sampleBefore == std::vector<size_t>{1});
    CHECK(chain->steps[2].sampleBefore == std::vector<size_t>{2} && !chain->steps[2].compute());

    using Light = LightingGraph;
    CHECK(!Light::compile({Shading::Forward, PassMode::Forward}));
    CHECK(!Light::compile({Shading::Deferred, PassMode::Ray, true}));
    auto contacts = Light::compile({Shading::Compute, PassMode::Deferred, true});
    CHECK(contacts && contacts->steps.size() == 2 && contacts->sampleImports.size() == 4);
    CHECK(contacts->steps[0].compute() && !contacts->steps[1].compute());
    CHECK(contacts->steps[0].sampleAfter == std::vector<size_t>{Light::Lit});
    CHECK(contacts->steps[1].predecessors == std::vector<size_t>{0});
    for (bool profile : {false, true})
    {
        auto shadows = Light::compile({Shading::Deferred, PassMode::Checkerboard, false, profile});
        CHECK(shadows && shadows->steps.size() == 5 && shadows->transitions == 13);
        const auto& steps = shadows->steps;
        CHECK(steps[0].pass.checkpoint && steps[0].sampleAfter.empty());
        CHECK(steps[1].updateStorage() && !steps[1].load() && steps[1].predecessors == std::vector<size_t>{0});
        CHECK(steps[1].outputLayout() == VK_IMAGE_LAYOUT_GENERAL && steps[1].sampleBefore.empty());
        CHECK(steps[1].sampleAfter == std::vector<size_t>{Light::Raw});
        CHECK(steps[2].pass.checkpoint == profile && steps[2].sampleAfter.size() == size_t(profile));
        CHECK(steps[3].sampleBefore.size() == size_t(!profile) && shadows->intervals[Light::History].exported);
        CHECK(!steps[4].compute() && steps[4].sampleAfter == std::vector<size_t>{Light::HDR});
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
    CHECK(order->steps[2].sampleBefore == std::vector<size_t>{0});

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
    std::puts("Image and buffer graph checks passed");
}
