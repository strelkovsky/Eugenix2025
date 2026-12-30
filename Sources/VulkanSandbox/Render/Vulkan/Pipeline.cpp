#include "Pipeline.h"

#include "DebugUtils.h"
#include "FrameSubmission.h"
#include "PipelineCache.h"
#include "ShaderModule.h"
#include "Texture.h"
#include <deque>

namespace Eugenix::Vulkan
{
    namespace
    {
        // Keep all modules alive until the synchronous pipeline creation call returns.
        struct Stages
        {
            std::deque<ShaderModule> modules;
            std::vector<VkPipelineShaderStageCreateInfo> stages;
            std::vector<std::string> names;

            Status add(const VulkanDeviceInfo& vk, ShaderSource& source, const std::filesystem::path& directory,
                       VkShaderStageFlagBits type, const std::string& name)
            {
                auto& module = modules.emplace_back();
                EX_TRY(module.load(vk.device, vk.allocator, source.shaderPath(name, directory)));
                VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
                stage.stage = type;
                stage.pName = "main";
                stage.module = module.Get();
                stages.push_back(stage);
                names.push_back(module.name());
                return {};
            }
        };

        void configureHeap(VkPipelineCreateFlags2CreateInfoKHR& flags, auto& info,
                           std::span<VkPipelineShaderStageCreateInfo> stages, const Pipelines::Target& target)
        {
            if (!target.mapping)
                return;
            flags.flags = info.flags | VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT;
            flags.pNext = info.pNext;
            info.pNext = &flags;
            info.layout = VK_NULL_HANDLE;
            for (auto& stage : stages)
                stage.pNext = target.mapping;
        }
    }

    Result<VkPipelineLayout> CreatePipelineLayout(
        VkDevice device, const VkAllocationCallbacks* allocator,
        const std::vector<VkDescriptorSetLayout>& setLayouts,
        const std::vector<VkPushConstantRange>& pushConstants)
    {
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = uint32_t(setLayouts.size());
        info.pSetLayouts = setLayouts.data();
        info.pushConstantRangeCount = uint32_t(pushConstants.size());
        info.pPushConstantRanges = pushConstants.data();
        VkPipelineLayout layout{};
        EX_TRY(checkResult(vkCreatePipelineLayout(device, &info, allocator, &layout), "vkCreatePipelineLayout"));
        return layout;
    }

    bool Pipelines::affected(const Program& p, const std::set<std::string>& changed)
    {
        return changed.contains(p.vertex) || changed.contains(p.fragment) ||
               changed.contains(p.task) || changed.contains(p.geometry) ||
               (!p.patch.empty() && (changed.contains(p.patch + ".tesc") || changed.contains(p.patch + ".tese")));
    }

    PipelineLibrary::PipelineLibrary(const VulkanDeviceInfo& vk, PipelineCache& cache, const DebugUtils& debug,
                                     ShaderSource& source)
        : _vk(vk), _cache(cache), _debug(debug), _source(source)
    {
    }

    PipelineLibrary::~PipelineLibrary()
    {
        clear();
    }

    void PipelineLibrary::clear()
    {
        for (auto& [key, pipeline] : _graphics)
            _cache.release(pipeline);
        for (auto& [key, pipeline] : _compute)
            _cache.release(pipeline);
        _graphics.clear();
        _compute.clear();
    }

    void PipelineLibrary::discardCompute(const std::string& name)
    {
        std::erase_if(_compute, [&](const auto& entry) {
            if (entry.first.first != name)
                return false;
            _cache.release(entry.second);
            return true;
        });
    }

    Result<const VkPipeline*> PipelineLibrary::graphics(Pipelines::Program program, Pipelines::Target target)
    {
        GraphicsKey key{std::move(program), target};
        if (auto it = _graphics.find(key); it != _graphics.end())
            return &it->second;

        VkPipeline pipeline{};
        EX_ASSIGN(pipeline, createGraphics(key, _source.directory()));
        return &_graphics.emplace(std::move(key), pipeline).first->second;
    }

    Result<VkPipeline> PipelineLibrary::compute(const std::string& name, Pipelines::Target target)
    {
        ComputeKey key{name, target};
        if (auto it = _compute.find(key); it != _compute.end())
            return it->second;

        VkPipeline pipeline{};
        EX_ASSIGN(pipeline, createCompute(key, _source.directory()));
        _compute.emplace(std::move(key), pipeline);
        return pipeline;
    }

    Result<size_t> PipelineLibrary::reload(const std::filesystem::path& directory,
                                           const std::set<std::string>& changed, const FrameSubmission& submission)
    {
        if (changed.empty())
            return 0;

        // Before the swap this owns candidates. After the swap it owns the retired handles.
        struct Replacements
        {
            PipelineCache& cache;
            std::vector<std::pair<VkPipeline*, VkPipeline>> items;

            ~Replacements()
            {
                for (auto& item : items)
                    cache.release(item.second);
            }
        } pending{_cache, {}};

        for (auto& [key, pipeline] : _graphics)
        {
            if (!affected(key.first, changed))
                continue;
            auto& item = pending.items.emplace_back(&pipeline, VK_NULL_HANDLE);
            EX_ASSIGN(item.second, createGraphics(key, directory));
        }
        for (auto& [key, pipeline] : _compute)
        {
            if (!changed.contains(key.first))
                continue;
            auto& item = pending.items.emplace_back(&pipeline, VK_NULL_HANDLE);
            EX_ASSIGN(item.second, createCompute(key, directory));
        }

        // Reload callbacks may also invalidate resources for stages that have no live pipeline.
        EX_TRY(submission.waitForFrames());
        for (auto& [live, replacement] : pending.items)
            std::swap(*live, replacement);
        return pending.items.size();
    }

    Result<VkPipeline> PipelineLibrary::createCompute(const ComputeKey& key, const std::filesystem::path& directory)
    {
        const auto& [name, target] = key;
        Stages modules;
        EX_TRY(modules.add(_vk, _source, directory, VK_SHADER_STAGE_COMPUTE_BIT, name));
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.layout = target.layout;
        ci.stage = modules.stages.front();
        VkPipelineCreateFlags2CreateInfoKHR flags{VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR};
        configureHeap(flags, ci, {&ci.stage, 1}, target);
        VkPipeline pipeline{};
        EX_ASSIGN(pipeline, _cache.create(ci, modules.names, target.extra));
        _debug.name(VK_OBJECT_TYPE_PIPELINE, pipeline, name.c_str());
        return pipeline;
    }

    Result<VkPipeline> PipelineLibrary::createGraphics(const GraphicsKey& key, const std::filesystem::path& directory)
    {
        using Pipelines::Blend;
        using Pipelines::Stencil;
        const auto& [p, target] = key;
        Stages modules;
        auto& stages = modules.stages;
        stages.reserve(5);
        auto add = [&](VkShaderStageFlagBits type, const std::string& name)
        {
            return modules.add(_vk, _source, directory, type, name);
        };

        // ID 0 is the local width. Mesh consumes the task width via ID 1.
        // Both stages use ID 2 for the number of words in each task payload entry.
        constexpr VkSpecializationMapEntry meshMap[] = {
            {0, 0, sizeof(uint32_t)},
            {1, sizeof(uint32_t), sizeof(uint32_t)},
            {2, 2 * sizeof(uint32_t), sizeof(uint32_t)}
        };
        constexpr VkSpecializationMapEntry taskMap[] = {
            {0, sizeof(uint32_t), sizeof(uint32_t)},
            {2, 2 * sizeof(uint32_t), sizeof(uint32_t)}
        };
        const uint32_t values[] = {p.meshGroupSize, p.taskGroupSize, p.taskEntryWords};
        const VkSpecializationInfo taskInfo{2, taskMap, sizeof(values), values};
        const uint32_t meshEntries = p.task.empty() || !p.taskGroupSize ? 1u : 3u;
        const VkSpecializationInfo meshInfo{meshEntries, meshMap, sizeof(values), values};

        if (!p.task.empty())
        {
            EX_TRY(add(VK_SHADER_STAGE_TASK_BIT_EXT, p.task));
            if (p.taskGroupSize)
                stages.back().pSpecializationInfo = &taskInfo;
        }
        EX_TRY(add(p.meshShader ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, p.vertex));
        if (p.meshShader && p.meshGroupSize)
            stages.back().pSpecializationInfo = &meshInfo;
        if (!p.patch.empty())
        {
            EX_TRY(add(VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, p.patch + ".tesc"));
            EX_TRY(add(VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, p.patch + ".tese"));
        }
        if (!p.geometry.empty())
            EX_TRY(add(VK_SHADER_STAGE_GEOMETRY_BIT, p.geometry));
        EX_TRY(add(VK_SHADER_STAGE_FRAGMENT_BIT, p.fragment));
        VkPipelineVertexInputStateCreateInfo vi{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        std::vector<VkVertexInputAttributeDescription> layoutAttributes;
        std::vector<VkVertexInputBindingDescription> layoutBindings;
        if (!p.vertexLayout.attributes.empty())
        {
            constexpr VkFormat formats[] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
                                            VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
            for (auto a : p.vertexLayout.attributes)
            {
                if (a.format == VK_FORMAT_UNDEFINED && (a.components == 0 || a.components > 4))
                    return fail(ErrorKind::InvalidState, "Invalid vertex attribute format");
                const auto format = a.format != VK_FORMAT_UNDEFINED ? a.format : formats[a.components - 1];
                layoutAttributes.push_back({a.location, a.binding, format, a.offset});
            }
            for (uint32_t i = 0; i < p.vertexLayout.strides.size(); ++i)
                if (auto stride = p.vertexLayout.strides[i])
                    layoutBindings.push_back({i, stride,
                                              p.vertexLayout.instanced[i] ? VK_VERTEX_INPUT_RATE_INSTANCE
                                                                          : VK_VERTEX_INPUT_RATE_VERTEX});
            vi.vertexBindingDescriptionCount = uint32_t(layoutBindings.size());
            vi.pVertexBindingDescriptions = layoutBindings.data();
            vi.vertexAttributeDescriptionCount = uint32_t(layoutAttributes.size());
            vi.pVertexAttributeDescriptions = layoutAttributes.data();
        }
        VkPipelineInputAssemblyStateCreateInfo ia{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = p.inputTopology();
        VkPipelineTessellationStateCreateInfo tess{
            VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
        tess.patchControlPoints = p.patchVertices;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.depthClampEnable = p.stencil == Stencil::Volume || p.stencil == Stencil::Inside;
        raster.lineWidth = p.lineWidth;
        raster.depthBiasEnable = p.bias;
        raster.depthBiasConstantFactor = raster.depthBiasSlopeFactor = 1.f;
        raster.frontFace = p.clockwise ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.polygonMode = p.wire ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
        raster.cullMode = p.cull;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = p.samples;
        VkPipelineDepthStencilStateCreateInfo ds{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = p.useDepth && p.depth != VK_FORMAT_UNDEFINED &&
                             p.stencil != Stencil::Inside && p.stencil != Stencil::Outline;
        ds.depthWriteEnable = ds.depthTestEnable && p.depthWrite;
        ds.depthCompareOp = p.wire ? VK_COMPARE_OP_LESS_OR_EQUAL : p.compare;
        if (p.stencil != Stencil::None)
        {
            ds.stencilTestEnable = true;
            ds.front.compareMask = ds.front.writeMask = 255;
            ds.front.reference = p.stencil == Stencil::Inside ? 0 : 1;
            ds.front.compareOp = (p.stencil == Stencil::Outline || p.stencil == Stencil::Inside)
                                     ? VK_COMPARE_OP_NOT_EQUAL
                                     : VK_COMPARE_OP_ALWAYS;
            if (p.stencil == Stencil::Mark)
                ds.front.passOp = VK_STENCIL_OP_REPLACE;
            ds.back = ds.front;
            if (p.stencil == Stencil::Volume)
            {
                ds.front.depthFailOp = VK_STENCIL_OP_DECREMENT_AND_WRAP;
                ds.back.depthFailOp = VK_STENCIL_OP_INCREMENT_AND_WRAP;
            }
        }
        VkPipelineColorBlendAttachmentState blends[ResourceEvents::maxColors]{};
        uint32_t count = 0;
        for (auto f : p.formats)
            if (f != VK_FORMAT_UNDEFINED)
            {
                auto& b = blends[count++];
                b.colorWriteMask = p.stencil == Stencil::Volume ? 0 : 15;
                b.blendEnable = p.blend != Blend::Opaque;
                b.srcColorBlendFactor = b.srcAlphaBlendFactor =
                    (p.blend == Blend::Alpha || p.blend == Blend::AlphaAdd) ? VK_BLEND_FACTOR_SRC_ALPHA
                                                                            : VK_BLEND_FACTOR_ONE;
                b.dstColorBlendFactor = b.dstAlphaBlendFactor =
                    (p.blend == Blend::Alpha || p.blend == Blend::Premultiplied)
                        ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
                if (p.blend == Blend::Weighted && count == 2)
                {
                    b.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
                    b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
                }
            }
        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = count;
        blend.pAttachments = blends;
        VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = states;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = count;
        rendering.pColorAttachmentFormats = p.formats.data();
        rendering.depthAttachmentFormat = p.depth;
        if (p.depth == depthFormat)
            rendering.stencilAttachmentFormat = p.depth;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        ci.pNext = target.renderPass ? nullptr : &rendering;
        ci.stageCount = uint32_t(stages.size());
        ci.pStages = stages.data();
        ci.pVertexInputState = p.meshShader ? nullptr : &vi;
        ci.pInputAssemblyState = p.meshShader ? nullptr : &ia;
        ci.pTessellationState = p.meshShader ? nullptr : &tess;
        ci.pViewportState = &vp;
        ci.pRasterizationState = &raster;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &blend;
        ci.pDynamicState = &dyn;
        ci.layout = target.layout;
        ci.renderPass = target.renderPass;
        VkPipelineCreateFlags2CreateInfoKHR flags{VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR};
        configureHeap(flags, ci, stages, target);
        VkPipeline pipeline{};
        EX_ASSIGN(pipeline, _cache.create(ci, modules.names, target.extra));
        if (_debug.namesEnabled())
            _debug.name(VK_OBJECT_TYPE_PIPELINE, pipeline, (p.vertex + " + " + p.fragment).c_str());
        return pipeline;
    }
} // namespace Eugenix::Vulkan
