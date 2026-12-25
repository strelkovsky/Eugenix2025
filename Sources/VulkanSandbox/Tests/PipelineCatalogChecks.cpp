#include "Render/Vulkan/PipelineCatalog.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Pipelines;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    Catalog catalog;
    const auto a = reinterpret_cast<VkPipeline>(uintptr_t(1));
    const auto b = reinterpret_cast<VkPipeline>(uintptr_t(2));
    const auto layout = reinterpret_cast<VkPipelineLayout>(uintptr_t(3));
    VkComputePipelineCreateInfo cs{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cs.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cs.stage.pName = "main";
    cs.layout = layout;
    const std::string name = "test.comp";
    catalog.created(a, cs, {&name, 1}, nullptr, 1., {});
    CHECK(catalog.live().empty());
    catalog.enabled = true;
    {
        VkDescriptorSetLayoutBinding slot{4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL};
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount = 1;
        set.pBindings = &slot;
        catalog.base.addSet(0, set);
        catalog.base.push = {VK_SHADER_STAGE_ALL, 0, 96};
        Layout extra;
        slot = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32, VK_SHADER_STAGE_FRAGMENT_BIT};
        extra.addSet(1, set);
        VkFormat format = VK_FORMAT_R16G16B16A16_SFLOAT;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &format;
        VkPipelineCreationFeedbackCreateInfo query{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
        query.pNext = &rendering;
        VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage = VK_SHADER_STAGE_MESH_BIT_EXT;
        stage.pName = "mesh";
        const uint32_t width = 64;
        VkSpecializationMapEntry entry{2, 0, sizeof(width)};
        VkSpecializationInfo spec{1, &entry, sizeof(width), &width};
        stage.pSpecializationInfo = &spec;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_GREATER;
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        VkPipelineColorBlendStateCreateInfo colors{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        colors.attachmentCount = 1;
        colors.pAttachments = &blend;
        VkGraphicsPipelineCreateInfo gfx{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gfx.layout = layout;
        gfx.pNext = &query;
        gfx.pDepthStencilState = &ds;
        gfx.pColorBlendState = &colors;
        gfx.stageCount = 1;
        gfx.pStages = &stage;
        std::string shader = "scene.mesh";
        VkPipelineCreationFeedback feedback{VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT |
            VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT, 2000000};
        catalog.created(a, gfx, {&shader, 1}, &extra, 3., feedback);
        shader.clear();
        format = VK_FORMAT_UNDEFINED;
        blend.blendEnable = VK_FALSE;
    }
    catalog.created(b, cs, {&name, 1}, nullptr, .1, {});
    const auto& graphics = catalog.live().at(a);
    const auto& compute = catalog.live().at(b);
    CHECK(graphics.stages[0].name == "scene.mesh" && graphics.stages[0].constants[0].second == 64);
    CHECK(graphics.valid && graphics.hit && graphics.driverMs == 2. && graphics.cpuMs == 3.);
    CHECK(graphics.layout.bindings.size() == 2 && graphics.layout.bindings[1].count == 32);
    CHECK(graphics.state.depth.depthCompareOp == VK_COMPARE_OP_GREATER && graphics.state.blend[0].blendEnable);
    CHECK(graphics.state.colors[0] == VK_FORMAT_R16G16B16A16_SFLOAT);
    CHECK(compute.compute && !compute.valid && !compute.hit && compute.layout.push.size == 96);
    CHECK(compute.layout.bindings.size() == 1 && compute.layout.bindings[0].slot == 4);
    catalog.bound(a);
    catalog.bound(a);
    catalog.bound(b);
    CHECK(!graphics.last && !compute.last);
    catalog.submitted();
    CHECK(graphics.last == 2 && compute.last == 1);
    catalog.bound(b);
    catalog.submitted();
    CHECK(!graphics.last && graphics.binds == 2 && compute.last == 1 && compute.binds == 2);

    const auto original = graphics.id;
    catalog.retired(a);
    catalog.created(a, cs, {&name, 1}, nullptr, 0., {});
    CHECK(catalog.live().at(a).id != original && !catalog.live().at(a).binds);
    catalog.retired(a);
    catalog.retired(b);
    CHECK(catalog.live().empty());
    return 0;
}
