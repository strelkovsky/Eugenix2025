#include "RenderGraph.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using Access = ResourceHistory::Access;
using Op = ResourceEvents::Op;
using View = RenderGraph::View;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    ResourceHistory::Frame f;
    RenderGraph graph;
    graph.build(f);
    CHECK(graph.nodes.empty() && graph.edges.empty());

    f.calls.passes.resize(6);
    f.calls.passes[4].screen = f.calls.passes[5].screen = true;
    f.calls.passes[5].screenLoad = true;
    f.calls.rows.emplace_back().command.kind = DrawTrace::Kind::Dispatch;
    DrawTrace::Resource mip0, mip1, both, other;
    mip1.mip = 1;
    both.levels = 2;
    other.layer = 1;
    auto& image = f.items["Color"];
    image.image = true;
    image.add({Access::Write, 0, 1, 0, &both});
    image.add({Access::Write, 1, 2, 0, &mip1});
    image.add({Access::Read, 2, 3, 0, &mip0});
    image.add({Access::Read, 3, 3, 0, &mip0});
    image.add({Access::Read, 4, 3, 0, &other});
    image.add({Access::ReadWrite, 5, 4, 0, &both});
    image.add({Access::Read, 6, 5, 0, &mip1});
    auto& normal = f.items["Normal"];
    normal.image = true;
    normal.add({Access::Write, 7, 1, 0, &mip0});
    normal.add({Access::Read, 8, 3, 0, &mip0});
    graph.build(f);
    CHECK(graph.nodes.size() == 6 && graph.edges.size() == 5);
    CHECK(graph.nodes[0].kind == RenderGraph::Kind::Compute);
    CHECK(graph.nodes[2].incoming.size() == 1 && graph.nodes[2].external.contains("Color"));
    const auto& edge = graph.edges[graph.nodes[2].incoming[0]];
    CHECK(edge.from == 0 && edge.to == 2 && edge.resources.size() == 2);
    CHECK(graph.nodes[3].incoming.size() == 2 && graph.nodes[4].incoming.size() == 1);
    CHECK(graph.nodes[5].incoming.size() == 1 && graph.edges.back().from < graph.edges.back().to);
    CHECK(graph.visible(3, View::Neighbors) == std::vector<bool>({true,true,false,true,true,false}));
    CHECK(graph.visible(5, View::Upstream) == std::vector<bool>({true,true,false,true,true,true}));
    CHECK(graph.visible(1, View::Downstream) == std::vector<bool>({false,true,false,true,true,true}));
    CHECK(graph.visible(0, View::All) == std::vector<bool>(6, true));

    ResourceHistory::Frame copy;
    copy.calls.passes.resize(3);
    auto& data = copy.items["Vertices"];
    copy.events = {{.op = Op::CopyWrite, .bytes = 64},
                   {.op = Op::CopyWrite, .afterPass = 1, .offset = 16, .bytes = 16},
                   {.op = Op::CopyRead, .afterPass = 2, .bytes = 64}};
    data.add({Access::Write, 0, 0, 0});
    data.add({Access::Write, 1, 0, 1});
    data.add({Access::Read, 2, 0, 2});
    data.add({Access::Storage, 3, 3, 0, &mip0});
    data.add({Access::Read, 4, 3, 0, &mip0});
    graph.build(copy);
    CHECK(graph.nodes.size() == 6 && graph.edges.size() == 2);
    CHECK(graph.nodes[4].incoming.size() == 2 && graph.nodes[4].external.empty());
    CHECK(graph.nodes[5].external.contains("Vertices") && graph.nodes[5].unknown.contains("Vertices"));
    CHECK(graph.nodes[5].incoming.empty());

    ResourceHistory::Frame cleared;
    cleared.calls.passes.resize(2);
    cleared.events = {{.op = Op::Clear, .pass = 1}, {.op = Op::Barrier, .from = VK_IMAGE_LAYOUT_UNDEFINED}};
    auto& target = cleared.items["Depth"];
    target.image = true;
    target.add({Access::Write, 0, 1, 0});
    target.add({Access::Barrier, 1, 0, 1});
    target.add({Access::Read, 2, 2, 0, &mip0});
    graph.build(cleared);
    CHECK(graph.edges.empty() && graph.nodes[1].external.contains("Depth"));

    ResourceEvents events;
    {
        ResourceEvents::Scope scope(&events, {});
        ResourceEvents::inPass(1);
        ResourceEvents::inPass(0);
        ResourceEvents::add({}, {.op = Op::CopyWrite});
    }
    CHECK(events.events.front().afterPass == 1 && events.events.front().before == 0);
    return 0;
}
