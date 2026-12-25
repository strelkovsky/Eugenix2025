#include "SyncAnalysis.h"
#include "Render/Vulkan/ImageScope.h"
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

    // A color target is sampled and written again. Neither transition alone orders both writes.
    ResourceHistory::Frame reuse;
    auto& target = reuse.items["Bloom"];
    target.image = true;
    DrawTrace::Resource attachment{.role = DrawTrace::Role::Attachment};
    target.add({Access::Write, 0, 1, 0, &attachment});
    target.add({Access::Barrier, 1, 0, 0});
    target.add({Access::Read, 2, 2, 1, &sampled});
    target.add({Access::Barrier, 3, 0, 1});
    target.add({Access::Write, 4, 3, 2, &attachment});
    reuse.calls.rows.resize(3);
    const auto transition = [](VkImageLayout from, VkImageLayout to, BarrierMode mode = BarrierMode::FragmentCompute)
    {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.oldLayout = from;
        b.newLayout = to;
        ImageScope::apply(b, mode);
        return ResourceEvents::Event{.op = Op::Barrier, .from = from, .to = to,
                                     .srcStage = b.srcStageMask, .dstStage = b.dstStageMask,
                                     .srcAccess = b.srcAccessMask, .dstAccess = b.dstAccessMask};
    };
    constexpr auto color = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    reuse.events = {transition(color, read), transition(read, color)};
    audit.build(reuse);
    CHECK(audit.dependencies.size() == 3 && audit.linked == 1 && !audit.review && !audit.broad && !audit.generic);
    CHECK(audit.dependencies[1].result == Verdict::Linked && audit.dependencies[1].hazard == Hazard::WAW);
    CHECK(audit.dependencies[1].firstBarrier == 0 && audit.dependencies[1].barrier == 1);
    reuse.events[1].srcAccess |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    reuse.events[1].srcStage |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    audit.build(reuse);
    CHECK(audit.linked == 1 && !audit.review);
    reuse.events[1].srcAccess &= ~VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    audit.build(reuse);
    CHECK(!audit.linked && audit.review == 1);
    reuse.events[1] = transition(read, color);
    reuse.events[1].srcStage = VK_PIPELINE_STAGE_2_COPY_BIT;
    audit.build(reuse);
    CHECK(!audit.linked && audit.review == 2);
    reuse.events[1] = transition(read, color);
    reuse.events[1].dstAccess = 0;
    audit.build(reuse);
    CHECK(!audit.linked && audit.review == 1);
    reuse.events[1] = transition(read, color);
    reuse.events[1].layer = 1;
    audit.build(reuse);
    CHECK(!audit.linked && audit.review == 2);

    reuse.events[1] = transition(read, color);
    reuse.events.push_back(transition(read, read));
    target.links.back().order = 5;
    target.links[3].order = 4;
    target.links.insert(target.links.begin() + 3, {Access::Barrier, 3, 0, 2});
    audit.build(reuse);
    CHECK(audit.linked == 1 && audit.dependencies[1].candidates == 3 && !audit.review);
    reuse.events.back().dstAccess = 0;
    audit.build(reuse);
    CHECK(!audit.linked && audit.review == 1 && audit.dependencies[1].result == Verdict::Chain);

    auto init = transition(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    CHECK(!init.srcStage && !init.srcAccess && init.dstStage == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    CHECK(init.dstAccess & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    const auto fill = transition(VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    CHECK(fill.srcStage == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT && fill.dstStage == fill.srcStage);
    CHECK(fill.srcAccess & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    CHECK(fill.dstAccess & VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    CHECK(fill.dstAccess & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    const auto toSample = transition(VK_IMAGE_LAYOUT_GENERAL, read);
    CHECK(toSample.srcAccess & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    CHECK(toSample.dstStage & VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    CHECK(toSample.dstStage & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    CHECK(toSample.dstAccess & VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    auto copy = transition(VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    CHECK(copy.srcStage == (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT));
    CHECK(copy.srcAccess & VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    CHECK(copy.dstAccess == VK_ACCESS_2_TRANSFER_READ_BIT);
    CHECK(transition(color, read, BarrierMode::Synchronization2).srcStage == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    CHECK(transition(color, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR).dstStage == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);

    ResourceHistory::Frame subrange;
    auto& args = subrange.items["Arguments"];
    subrange.events = {{.op = Op::CopyWrite, .bytes = 64},
                       {.op = Op::BufferBarrier, .offset = 16, .bytes = 32,
                        .srcStage = VK_PIPELINE_STAGE_2_COPY_BIT, .dstStage = VK_PIPELINE_STAGE_2_COPY_BIT,
                        .srcAccess = VK_ACCESS_2_TRANSFER_WRITE_BIT, .dstAccess = VK_ACCESS_2_TRANSFER_READ_BIT},
                       {.op = Op::CopyRead, .bytes = 64}};
    args.add({Access::Write, 0, 0, 0});
    args.add({Access::Barrier, 1, 0, 1});
    args.add({Access::Read, 2, 0, 2});
    audit.build(subrange);
    CHECK(audit.buffers == 1 && !audit.images && !audit.globals);
    CHECK(audit.dependencies.size() == 3 && audit.review == 2);
    CHECK(audit.dependencies[1].result == Verdict::Direct && audit.dependencies[1].first == 16);
    subrange.events[1].offset = 0;
    subrange.events[1].bytes = VK_WHOLE_SIZE;
    audit.build(subrange);
    CHECK(audit.dependencies.size() == 1 && !audit.review);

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
