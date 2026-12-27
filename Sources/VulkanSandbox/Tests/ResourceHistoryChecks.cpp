#include "ResourceHistory.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using Op = ResourceEvents::Op;
using Access = ResourceHistory::Access;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    const auto cmd = reinterpret_cast<VkCommandBuffer>(uintptr_t(1));
    const auto image = reinterpret_cast<VkImage>(uintptr_t(2));
    const auto buffer = reinterpret_cast<VkBuffer>(uintptr_t(3));
    struct Image { VkImage value; VkImage handle() const { return value; } } texture{image};
    struct Buffer { VkBuffer handle() const { return reinterpret_cast<VkBuffer>(uintptr_t(3)); } } data;
    struct Entry { std::string name; Image* image{}; Buffer* buffer{}; VkFormat transientFormat{}; };
    const Entry list[] = {{"Color", &texture, nullptr, VK_FORMAT_R8G8B8A8_UNORM}, {"Args", nullptr, &data}};
    std::map<VkImage, const std::string*> images{{image, &list[0].name}};
    std::map<VkBuffer, const std::string*> buffers{{buffer, &list[1].name}};
    Memory::Snapshot snapshot;
    snapshot.allocations.push_back({{.image = image}, 5, 2048});
    snapshot.allocations.push_back({{.buffer = buffer}, 6, 32});
    ResourceEvents events;
    {
        ResourceEvents::Scope capture(&events, cmd);
        const auto depth = reinterpret_cast<VkImage>(uintptr_t(4));
        ResourceEvents::attachment(cmd, ResourceEvents::maxColors - 1, image, false, 0, 1);
        ResourceEvents::attachment(cmd, ResourceEvents::depthSlot, depth, true, 0, 1);
        ResourceEvents::clear(cmd, ResourceEvents::maxColors - 1);
        ResourceEvents::clear(cmd, ResourceEvents::depthSlot);
        CHECK(events.events.size() == 4);
        CHECK(events.events[2].image == image && !events.events[2].depth);
        CHECK(events.events[3].image == depth && events.events[3].depth);
    }
    DrawTrace trace;
    Pipelines::Catalog pipelines;
    ResourceHistory history;
    {
        ResourceEvents::Scope capture(&events, cmd);
        ResourceEvents::add({}, {.op = Op::Upload, .image = image});
        ResourceEvents::copy(cmd, {}, buffer, {0, 4, 12});
        trace.start(10);
        trace.begin("Compute");
        trace.image(image, DrawTrace::Access::Target, 1, 0, 12);
        trace.buffer(buffer, DrawTrace::Access::Storage, 4);
        trace.record(pipelines, {DrawTrace::Kind::Dispatch});
        trace.end();
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.image = image;
        b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 1, 2, 0, 6};
        b.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
        ResourceEvents::barrier(cmd, b, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
        ResourceEvents::add(cmd, {.op = Op::Global});
        trace.begin("Lighting");
        trace.bind(pipelines, {});
        trace.image(image, DrawTrace::Access::Input, 0, 0, 5, 4, 6);
        trace.record(pipelines, {DrawTrace::Kind::Indirect}, buffer);
        trace.end();
        trace.begin("Clear only");
        ResourceEvents::attachment(cmd, 0, image, false, 0, 1);
        trace.end();
        trace.finish(images, buffers);
    }
    ResourceEvents::add(cmd, {.op = Op::Fill, .buffer = buffer});
    history.push(trace.take(), events, list, snapshot);
    const auto& f = history.at(0);
    const auto& color = f.items.find("Color")->second;
    const auto& args = f.items.find("Args")->second;
    CHECK(color.transientFormat == VK_FORMAT_R8G8B8A8_UNORM && !args.transientFormat);
    CHECK(color.allocation == 5 && color.reads == 1 && color.writes == 2 && color.barriers == 1);
    CHECK(color.links.size() == 4 && color.links[0].binding->slot == 12 && color.links[0].pass == 1);
    CHECK(color.links[1].access == Access::Barrier && !color.links[1].pass);
    const auto& barrier = f.events[color.links[1].index];
    CHECK(!barrier.image && barrier.before == 1 && barrier.mip == 1 && barrier.levels == 2 && barrier.layers == 6);
    CHECK(barrier.srcAccess == VK_ACCESS_2_SHADER_WRITE_BIT && barrier.to == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    CHECK(f.global.size() == 1 && f.global[0].order > color.links[1].order && f.global[0].order < color.links[2].order);
    CHECK(color.links[2].binding->levels == 4 && color.links[2].binding->layers == 6 && color.links[3].pass == 3);
    CHECK(args.allocation == 6 && args.reads == 1 && args.writes == 1 && args.storage == 1);
    CHECK(f.events[args.links[0].index].offset == 4 && args.links[2].binding->role == DrawTrace::Role::Arguments);

    snapshot.allocations[0].id = 9;
    for (size_t i = 0; i < ResourceHistory::capacity; ++i)
        history.push({11 + i}, {}, list, snapshot);
    CHECK(history.size() == ResourceHistory::capacity && history.at(0).calls.number == 11);
    CHECK(history.at(0).items.find("Color")->second.allocation == 9);
    DrawTrace::Row row;
    struct State
    {
        VkPipelineDepthStencilStateCreateInfo depth{};
        std::vector<VkPipelineColorBlendAttachmentState> blend;
    } state;
    state.depth.depthTestEnable = true;
    state.blend.resize(2);
    state.blend[1].colorWriteMask = 15;
    state.blend[1].blendEnable = true;
    row.attachments(state);
    CHECK(row.attachmentReads == 18 && row.attachmentWrites == 2);
    state.depth.depthWriteEnable = true;
    row.attachments(state);
    CHECK(row.attachmentWrites == 18);
    history.clear();
    CHECK(history.size() == 0);

    // A batch is one command, even when a member is absent from the sample catalog.
    {
        ResourceEvents::Scope capture(&events, cmd);
        VkImageMemoryBarrier2 group[2]{};
        group[0].image = reinterpret_cast<VkImage>(uintptr_t(4));
        group[1].image = image;
        group[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 2, 1, 0, 1};
        group[1].dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        group[1].dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 2;
        info.pImageMemoryBarriers = group;
        ResourceEvents::barriers2({}, info); // Different command buffer.
        ResourceEvents::barriers2(cmd, info);
        VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        info.imageMemoryBarrierCount = 0;
        info.memoryBarrierCount = 1;
        info.pMemoryBarriers = &memory;
        ResourceEvents::barriers2(cmd, info);
    }
    CHECK(events.events.size() == 3 && events.events[0].call == 1 && events.events[0].batchIndex == 1);
    history.push({100}, events, list, snapshot);
    const auto& captured = history.at(0);
    CHECK(captured.barriers.calls == 2 && captured.barriers.batches == 1);
    CHECK(captured.barriers.saved == 1 && captured.barriers.largest == 2);
    CHECK(captured.events.size() == 2 && captured.events[0].call == 1 && captured.events[1].call == 2);
    CHECK(captured.events[0].batchIndex == 2 && captured.events[0].batchSize == 2 && captured.events[0].mip == 2);
    CHECK(captured.events[0].dstAccess == VK_ACCESS_2_SHADER_SAMPLED_READ_BIT && captured.events[1].batchSize == 1);
    history.clear();

    // Two VkImages can name one allocation without merging their access histories.
    const auto alias = reinterpret_cast<VkImage>(uintptr_t(4));
    Image other{alias};
    const Entry pair[] = {{"Owner", &texture}, {"Alias", &other}};
    snapshot.allocations[0].resource.alias = alias;
    history.push({101}, {}, pair, snapshot);
    const auto& shared = history.at(0).items;
    CHECK(shared.at("Owner").allocation == 9 && shared.at("Alias").allocation == 9);
    CHECK(shared.at("Alias").bytes == 2048);
    history.clear();
    snapshot.allocations[0].resource.alias = {};
    snapshot.allocations[0].resource.images = {{image, 0, 512}, {alias, 1024, 256}};
    history.push({102}, {}, pair, snapshot);
    const auto& region = history.at(0).items.at("Alias");
    CHECK(region.bytes == 2048 && region.allocation == 9 && region.bindingOffset == 1024 && region.bindingBytes == 256);
    history.clear();

    {
        ResourceEvents::Scope capture(&events, cmd);
        VkBufferMemoryBarrier2 dependency{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
        dependency.buffer = buffer;
        dependency.offset = 8;
        dependency.size = 16;
        dependency.dstAccessMask = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
        VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.memoryBarrierCount = info.bufferMemoryBarrierCount = 1;
        info.pMemoryBarriers = &memory;
        info.pBufferMemoryBarriers = &dependency;
        ResourceEvents::barriers2(cmd, info);
    }
    history.push({102}, events, list, snapshot);
    const auto& recorded = history.at(0);
    CHECK(recorded.barriers.calls == 1 && recorded.barriers.saved == 1 && recorded.global.size() == 1);
    CHECK(recorded.items.at("Args").barriers == 1 && recorded.events.size() == 2);
    const auto& edge = recorded.events[1];
    CHECK(edge.op == Op::BufferBarrier && edge.batchIndex == 2 && edge.batchSize == 2);
    CHECK(edge.offset == 8 && edge.bytes == 16 && edge.dstAccess == VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    history.clear();

    // A logical buffer inherits the block ID and size, but keeps its own binding range.
    snapshot.allocations[1].resource.buffer = reinterpret_cast<VkBuffer>(uintptr_t(5));
    snapshot.allocations[1].resource.bindings = {{buffer, 16, 12}};
    history.push({103}, {}, list, snapshot);
    const auto& slice = history.at(0).items.at("Args");
    CHECK(slice.allocation == 6 && slice.bytes == 32 && slice.bindingOffset == 16 && slice.bindingBytes == 12);
    history.clear();

    // Check truncation and the aggregate budget independently of the 60-frame capacity.
    {
        ResourceEvents::Scope capture(&events, cmd);
        for (size_t i = 0; i <= ResourceEvents::limit; ++i)
            ResourceEvents::add(cmd, {.op = Op::Global});
    }
    CHECK(events.omitted == 1 && events.events.size() == ResourceEvents::limit);
    CHECK(!events.barriers.calls && !events.barriers.saved);
    const auto retained = ResourceHistory::budget / (ResourceEvents::limit + 2);
    for (size_t i = 0; i <= retained; ++i)
        history.push({i}, events, list, snapshot);
    CHECK(history.size() == retained && history.at(0).calls.number == 1 && history.at(0).omitted == 1);
    return 0;
}
