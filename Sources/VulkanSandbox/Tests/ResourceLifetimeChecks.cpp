#include "ResourceLifetime.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using Access = ResourceHistory::Access;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    ResourceLifetime model;
    ResourceHistory::Frame f;
    model.build(f);
    CHECK(!model.peak && model.liveBytes.empty() && model.peakNode == RenderGraph::none);

    f.calls.passes.resize(5);
    DrawTrace::Resource binding;
    auto image = [&](const char* name, size_t pass, uint64_t bytes) -> auto&
    {
        auto& item = f.items[name];
        item.image = true;
        item.transientFormat = VK_FORMAT_R8G8B8A8_UNORM;
        item.allocation = f.items.size();
        item.bytes = bytes;
        item.add({Access::Write, 0, pass, 0, &binding});
        return item;
    };
    auto& a = image("A", 1, 100);
    a.add({Access::Read, 1, 3, 0, &binding});
    image("B", 3, 60);
    image("C", 4, 120);
    image("D", 5, 110);
    model.build(f);
    CHECK(model.catalog == 390 && model.peak == 160 && model.peakNode == 2);
    CHECK(model.liveBytes == std::vector<uint64_t>({100, 100, 160, 120, 110}));
    CHECK(model.groups == 1 && model.slots.size() == 2 && model.slots[0].members.size() == 3);
    CHECK(model.slots[0].bytes == 120 && model.savings == 210 && model.eligible == 390);
    CHECK(model.candidate(model.spans[0]) && !model.candidate(model.spans[1]));

    f.items["C"].memoryType = 1;
    f.items["D"].transientFormat = VK_FORMAT_R32_SFLOAT;
    image("Persistent", 5, 5).transientFormat = VK_FORMAT_UNDEFINED;
    image("Buffer", 5, 10).image = false;
    image("Idle", 5, 7).links.clear();
    image("Unknown", 5, 0).allocation = 0;
    auto& external = image("External", 5, 3);
    external.links.insert(external.links.begin(), {Access::Read, 0, 4, 0, &binding});
    image("Storage", 4, 8).add({Access::Storage, 1, 5, 0, &binding});
    model.build(f);
    CHECK(!model.groups && !model.savings && model.eligible == 390 && model.untracked == 1);
    CHECK(model.catalog == 423 && model.liveBytes.back() == 136 && !model.spans.back().used());

    f.items["C"].memoryType = 0;
    f.items["B"].allocation = a.allocation;
    model.build(f);
    CHECK(!model.savings && model.eligible == 230 && model.catalog == 363);
    CHECK(model.liveBytes[2] == 100 && model.spans.front().shared);

    // Same allocation, independent regions. Count the heap once but both live ranges at node 3.
    a.bytes = f.items["B"].bytes = 192;
    a.bindingBytes = 100;
    f.items["B"].bindingOffset = 128;
    f.items["B"].bindingBytes = 60;
    model.build(f);
    CHECK(model.catalog == 455 && model.liveBytes[2] == 160 && !model.spans.front().shared);
    f.items["B"].bindingOffset = 0;
    model.build(f);
    CHECK(model.catalog == 455 && model.liveBytes[2] == 100 && model.spans.front().shared);

    a.bytes = 100;
    f.items["B"].bytes = 60;
    a.bindingBytes = f.items["B"].bindingBytes = 0;
    f.items["B"].allocation = 2;
    f.events.push_back({.op = ResourceHistory::Op::CopyRead, .afterPass = 4});
    a.add({Access::Read, 2, 0, 0});
    model.build(f);
    CHECK(model.spans.front().last == 4 && model.graph.nodes[4].kind == RenderGraph::Kind::Transfer);
    CHECK(model.peak == 231 && model.savings == 60);
    f.omitted = 1;
    model.build(f);
    CHECK(!model.eligible && !model.savings && model.slots.empty());
    std::puts("Resource lifetime checks passed");
}
