#include "SyncAnalysis.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using Access = ResourceHistory::Access;
using Op = ResourceEvents::Op;
using Hazard = SyncAnalysis::Hazard;
using Verdict = SyncAnalysis::Verdict;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    SyncAnalysis audit;
    ResourceHistory::Frame f;
    audit.build(f);
    CHECK(audit.dependencies.empty() && audit.barriers.empty());

    f.calls.rows.resize(2);
    f.calls.rows[0].command.kind = DrawTrace::Kind::Dispatch;
    DrawTrace::Resource output{.role = DrawTrace::Role::Descriptor, .slot = 12};
    DrawTrace::Resource sampled{.role = DrawTrace::Role::Descriptor, .slot = 5};
    auto& image = f.items["Color"];
    image.image = true;
    image.add({Access::Write, 0, 1, 0, &output});
    image.add({Access::Barrier, 1, 0, 0});
    image.add({Access::Read, 3, 2, 1, &sampled});
    auto& e = f.events.emplace_back();
    e.op = Op::Barrier;
    e.from = VK_IMAGE_LAYOUT_GENERAL;
    e.to = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    e.srcStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    e.dstStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    e.srcAccess = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    e.dstAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    audit.build(f);
    CHECK(audit.images == 1 && !audit.broad && !audit.review && !audit.repeated);
    CHECK(audit.dependencies.size() == 1 && audit.dependencies[0].hazard == Hazard::RAW);
    CHECK(audit.barriers[0].matches == 1 && audit.dependencies[0].result == Verdict::Direct);

    for (size_t i = 0; i < 40000; ++i)
        image.add({Access::Read, 4 + i, 2, 1, &sampled});
    audit.build(f);
    CHECK(!audit.limited && audit.dependencies.size() == 1 && audit.dependencies[0].uses == 40001);
    image.links.resize(3);

    e.dstAccess = 0;
    audit.build(f);
    CHECK(audit.review == 1 && audit.dependencies[0].result == Verdict::Scope);
    e.dstAccess = VK_ACCESS_2_MEMORY_READ_BIT;
    e.dstStage = VK_PIPELINE_STAGE_2_COPY_BIT;
    audit.build(f);
    CHECK(audit.generic == 1 && audit.review == 1);
    e.dstStage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    audit.build(f);
    CHECK(audit.broad == 1 && audit.review == 0);

    // Barrier covers only one of the two mip levels.
    sampled.levels = output.levels = 2;
    audit.build(f);
    CHECK(audit.dependencies.size() == 2 && audit.review == 1);
    CHECK(audit.dependencies[1].first == (uint64_t(1) << 32) && audit.dependencies[1].result == Verdict::Gap);
    e.levels = 2;
    image.add({Access::Read, 4, 2, 1, &sampled});
    audit.build(f);
    CHECK(audit.dependencies.size() == 1 && audit.dependencies[0].levels == 2 && audit.dependencies[0].uses == 2);
    image.links.pop_back();
    e.levels = 1;
    e.layer = 1;
    audit.build(f);
    // Both mips miss the barrier on a different layer, producing one contiguous gap.
    CHECK(audit.review == 1 && audit.dependencies.size() == 1);
    CHECK(audit.dependencies[0].result == Verdict::Gap && audit.dependencies[0].levels == 2);
    sampled.layer = 1;
    audit.build(f);
    CHECK(audit.dependencies.empty());
    sampled.layer = e.layer = 0;
    sampled.levels = output.levels = 1;
    e.srcStage = VK_PIPELINE_STAGE_2_COPY_BIT;
    f.events.push_back({.op = Op::Global, .srcStage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        .dstStage = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, .srcAccess = VK_ACCESS_2_MEMORY_WRITE_BIT,
                        .dstAccess = VK_ACCESS_2_MEMORY_READ_BIT});
    f.global.push_back({Access::Global, 2, 0, 1});
    audit.build(f);
    CHECK(audit.globals == 1 && audit.review == 0 && audit.dependencies[0].barrier == 1);
    f.events[1].srcAccess = 0;
    audit.build(f);
    CHECK(audit.dependencies[0].result == Verdict::Chain && audit.review == 1);
    f.omitted = 1;
    audit.build(f);
    CHECK(audit.dependencies.empty() && audit.barriers.size() == 2);

    ResourceHistory::Frame buffers;
    auto& b = buffers.items["Data"];
    buffers.events = {{.op = Op::CopyRead, .bytes = 32},
                      {.op = Op::Global, .srcStage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                       .dstStage = VK_PIPELINE_STAGE_2_COPY_BIT},
                      {.op = Op::CopyWrite, .offset = 16, .bytes = 32},
                      {.op = Op::CopyWrite, .offset = 32, .bytes = 16}};
    b.add({Access::Read, 0, 0, 0});
    b.add({Access::Write, 2, 0, 2});
    b.add({Access::Write, 3, 0, 3});
    buffers.global.push_back({Access::Global, 1, 0, 1});
    audit.build(buffers);
    CHECK(audit.dependencies.size() == 2 && audit.review == 1);
    CHECK(audit.dependencies[0].hazard == Hazard::WAR && audit.dependencies[0].result == Verdict::Direct);
    CHECK(audit.dependencies[0].first == 16 && audit.dependencies[0].end == 32);
    CHECK(audit.dependencies[1].hazard == Hazard::WAW && audit.dependencies[1].result == Verdict::Gap);
    b.links[1].access = Access::Storage;
    b.storage = 1;
    audit.build(buffers);
    CHECK(audit.unknown == 1 && audit.dependencies.empty());

    ResourceHistory::Frame repeated;
    repeated.events = {{.op = Op::Barrier, .from = VK_IMAGE_LAYOUT_GENERAL, .to = VK_IMAGE_LAYOUT_GENERAL},
                       {.op = Op::Barrier, .from = VK_IMAGE_LAYOUT_GENERAL, .to = VK_IMAGE_LAYOUT_GENERAL}};
    repeated.swapchain = {{Access::Barrier, 1, 0, 0}, {Access::Barrier, 2, 0, 1}};
    audit.build(repeated);
    CHECK(audit.images == 2 && audit.repeated == 1 && audit.barriers[1].name == "Swapchain");
    repeated.events[1].before = 1;
    audit.build(repeated);
    CHECK(!audit.repeated);
    repeated.events[1].before = 0;
    repeated.swapchain[1].order = 3;
    audit.build(repeated);
    CHECK(!audit.repeated);
    return 0;
}
