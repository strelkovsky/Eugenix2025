#include "DrawTrace.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using Kind = DrawTrace::Kind;
using Role = DrawTrace::Role;
using Access = DrawTrace::Access;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    Pipelines::Catalog catalog;
    catalog.enabled = true;
    const auto pipeline = reinterpret_cast<VkPipeline>(uintptr_t(1));
    VkVertexInputBindingDescription stream{1, 16, VK_VERTEX_INPUT_RATE_VERTEX};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.pVertexBindingDescriptions = &stream;
    vi.vertexBindingDescriptionCount = 1;
    VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stage.pName = "main";
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = 1;
    info.pStages = &stage;
    info.pVertexInputState = &vi;
    const std::string shader = "scene.frag";
    catalog.created(pipeline, info, {&shader, 1}, nullptr, 1., {});

    const auto a = reinterpret_cast<VkBuffer>(uintptr_t(2));
    const auto b = reinterpret_cast<VkBuffer>(uintptr_t(3));
    const auto image = reinterpret_cast<VkImage>(uintptr_t(4));
    const std::string vertices = "vertices", indices = "indices";
    std::string texture = "texture";
    const std::map<VkBuffer, const std::string*> buffers{{a, &vertices}, {b, &indices}};
    const std::map<VkImage, const std::string*> images{{image, &texture}};

    DrawTrace trace;
    trace.begin("idle");
    trace.record(catalog, {Kind::Draw, 3, 1});
    CHECK(trace.frame().rows.empty());

    trace.start(7);
    trace.begin("");
    trace.image(image, Access::Target, 1, 3, -1);
    trace.vertex(0, b, 0); // Not consumed by this pipeline.
    trace.vertex(1, a, 16);
    trace.index(b, 8, VK_INDEX_TYPE_UINT16);
    trace.bind(catalog, pipeline);
    trace.buffer(a, Access::Storage, 2, 256, 64);
    trace.record(catalog, {Kind::Indexed, 12, 4, 3, 8, -2});
    trace.bind(catalog, pipeline); // Same pipeline, different descriptors.
    trace.image(image, Access::Input, 0, 0, 13, 1, 1, false, false, 2);
    trace.image(image, Access::Input, 0, 0, 15);
    trace.record(catalog, {Kind::Draw, 6, 1});
    trace.end();
    trace.begin("Geometry");
    trace.bind(catalog, pipeline);
    trace.record(catalog, {.kind = Kind::Count, .count = 100, .stride = 20, .offset = 80, .countOffset = 2000}, a, b);
    trace.end();
    trace.finish(images, buffers);
    catalog.retired(pipeline);
    texture.clear();

    const auto& f = trace.frame();
    CHECK(!trace.recording() && f.number == 7 && f.rows.size() == 3 && f.passes.size() == 2 && f.indirect == 1);
    CHECK(f.passes[0].name == shader && f.passes[0].targets.size() == 1 && f.passes[0].targets[0].layer == 3);
    CHECK(!f.passes[0].targets[0].image && f.passes[0].targets[0].name == "texture");
    const auto& first = f.rows[0];
    CHECK(first.pipeline == 1 && first.shader == shader && first.command.base == -2 && first.command.firstInstance == 8);
    CHECK(first.resources.size() == 3 && first.resources[0].role == Role::Vertex && first.resources[0].offset == 16);
    CHECK(first.resources[1].role == Role::Index && first.indexType == VK_INDEX_TYPE_UINT16);
    CHECK(first.resources[2].offset == 256 && first.resources[2].bytes == 64 && !first.resources[2].buffer);
    CHECK(f.rows[1].resources.size() == 3 && f.rows[1].resources[1].name == "texture");
    CHECK(f.rows[1].resources[1].slot == 13 && f.rows[1].resources[1].element == 2);
    CHECK(f.rows[1].resources[2].slot == 15 && f.rows[1].resources[2].element == 0);
    CHECK(f.rows[2].pass == 1 && f.passes[1].targets.empty() && f.rows[2].resources.size() == 4);
    CHECK(f.rows[2].resources[2].role == Role::Arguments && f.rows[2].resources[2].offset == 80);
    CHECK(f.rows[2].resources[3].role == Role::Counter && f.rows[2].resources[3].offset == 2000);
    CHECK(f.rows[2].resources[2].bytes == 2000 && f.rows[2].resources[3].bytes == sizeof(uint32_t));

    trace.start(8);
    trace.begin("Compute");
    for (size_t i = 0; i < DrawTrace::limit + 3; ++i)
        trace.record(catalog, {.kind = Kind::Dispatch, .groups = {3, 5, 1}});
    trace.end();
    trace.finish(images, buffers);
    CHECK(f.rows.size() == DrawTrace::limit && f.omitted == 3 && f.dispatches == DrawTrace::limit);
    CHECK(f.rows.front().resources.empty() && f.rows.front().command.groups.height == 5 && !f.indirect);
    return 0;
}
