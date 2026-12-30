#pragma once

#include "ShaderReflection.h"
#include <cstdint>
#include <cstring>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace Eugenix::Vulkan::Pipelines
{
    struct Binding
    {
        uint32_t set{}, slot{}, count{};
        VkDescriptorType type{};
        VkShaderStageFlags stages{};
    };

    struct Layout
    {
        std::vector<Binding> bindings;
        VkPushConstantRange push{};

        void addSet(uint32_t set, const VkDescriptorSetLayoutCreateInfo& info)
        {
            for (const auto& b : std::span(info.pBindings, info.bindingCount))
                bindings.push_back({set, b.binding, b.descriptorCount, b.descriptorType, b.stageFlags});
        }
    };

    struct Mapping
    {
        uint32_t set{}, slot{}, offset{}, stride{}, pushOffset{};
        bool indexed{};
    };

    struct Stage
    {
        VkShaderStageFlagBits type{};
        std::string name, entry;
        ShaderReflection reflection;
        std::vector<std::pair<uint32_t, uint32_t>> constants;
    };

    struct State
    {
        bool renderPass{};
        uint32_t subpass{}, patchSize{};
        VkPrimitiveTopology topology{};
        VkSampleCountFlagBits samples{};
        std::vector<VkVertexInputBindingDescription> streams;
        std::vector<VkVertexInputAttributeDescription> attributes;
        std::vector<VkDynamicState> dynamic;
        VkPipelineRasterizationStateCreateInfo raster{};
        VkPipelineDepthStencilStateCreateInfo depth{};
        std::vector<VkPipelineColorBlendAttachmentState> blend;
        std::vector<VkFormat> colors;
        VkFormat depthFormat{}, stencilFormat{};
    };

    struct Record
    {
        uint64_t id{}, binds{};
        uint32_t last{}, pending{};
        bool compute{}, valid{}, hit{};
        double cpuMs{}, driverMs{};
        std::vector<Stage> stages;
        State state;
        Layout layout;
        std::vector<Mapping> mappings;
    };

    // The sample creates and records pipelines on the render thread. All create-info
    // pointers, including shader entry points and extension chains, are temporary.
    class Catalog
    {
      public:
        bool enabled{};
        Layout base;
        const auto& live() const { return _live; }
        uint64_t revision() const { return _revision; }

        template<class Info>
        void created(VkPipeline pipeline, const Info& info, std::span<const std::string> names,
                     const Layout* extra, double cpuMs, const VkPipelineCreationFeedback& feedback)
        {
            if (!enabled)
                return;
            auto& record = _live[pipeline];
            record.id = ++_serial;
            ++_revision;
            record.cpuMs = cpuMs;
            record.valid = (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) != 0;
            if (record.valid)
            {
                record.hit = (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT) != 0;
                record.driverMs = double(feedback.duration) * 1e-6;
            }
            if (info.layout)
            {
                record.layout = base;
                if (extra)
                    record.layout.bindings.insert(record.layout.bindings.end(), extra->bindings.begin(),
                                                  extra->bindings.end());
            }
            capture(record, info, names);
        }

        void reflected(VkPipeline pipeline, size_t index, const ShaderReflection& reflection)
        {
            if (auto it = _live.find(pipeline); it != _live.end() && index < it->second.stages.size())
                it->second.stages[index].reflection = reflection;
        }

        void retired(VkPipeline pipeline)
        {
            if (enabled && _live.erase(pipeline))
                ++_revision;
        }

        void bound(VkPipeline pipeline)
        {
            if (!enabled)
                return;
            if (auto it = _live.find(pipeline); it != _live.end())
                ++it->second.pending;
        }

        void submitted()
        {
            for (auto& [handle, record] : _live)
            {
                record.last = record.pending;
                record.binds += record.pending;
                record.pending = 0;
            }
        }

      private:
        std::map<VkPipeline, Record> _live;
        uint64_t _serial{}, _revision{};

        template<class T>
        static const T* extension(const void* chain, VkStructureType type)
        {
            for (auto* p = static_cast<const VkBaseInStructure*>(chain); p; p = p->pNext)
                if (p->sType == type)
                    return reinterpret_cast<const T*>(p);
            return nullptr;
        }

        static void stage(Record& r, const VkPipelineShaderStageCreateInfo& s, std::span<const std::string> names)
        {
            const size_t index = r.stages.size();
            auto& item = r.stages.emplace_back();
            item.type = s.stage;
            item.name = index < names.size() ? names[index] : "(unnamed)";
            item.entry = s.pName;
            if (const auto* spec = s.pSpecializationInfo)
            {
                // All specialization values used by the sandbox are uint32_t.
                for (const auto& constant : std::span(spec->pMapEntries, spec->mapEntryCount))
                {
                    if (constant.size != sizeof(uint32_t) || constant.offset > spec->dataSize ||
                        spec->dataSize - constant.offset < sizeof(uint32_t))
                        continue;
                    uint32_t value{};
                    std::memcpy(&value, static_cast<const uint8_t*>(spec->pData) + constant.offset, sizeof(value));
                    item.constants.emplace_back(constant.constantID, value);
                }
            }

#ifdef VK_EXT_descriptor_heap
            // DescriptorHeaps::configure installs the same mapping for all graphics stages.
            if (!r.mappings.empty())
                return;
            const auto* heap = extension<VkShaderDescriptorSetAndBindingMappingInfoEXT>(
                s.pNext, VK_STRUCTURE_TYPE_SHADER_DESCRIPTOR_SET_AND_BINDING_MAPPING_INFO_EXT);
            if (!heap)
                return;
            for (const auto& map : std::span(heap->pMappings, heap->mappingCount))
            {
                if (map.source == VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_PUSH_INDEX_EXT)
                {
                    const auto& src = map.sourceData.pushIndex;
                    r.mappings.push_back({map.descriptorSet, map.firstBinding, src.heapOffset,
                                          src.heapArrayStride, src.pushOffset, true});
                }
                else if (map.source == VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_CONSTANT_OFFSET_EXT)
                {
                    const auto& src = map.sourceData.constantOffset;
                    r.mappings.push_back({map.descriptorSet, map.firstBinding, src.heapOffset, src.heapArrayStride});
                }
            }
#endif
        }

        static void capture(Record& r, const VkComputePipelineCreateInfo& info, std::span<const std::string> names)
        {
            r.compute = true;
            stage(r, info.stage, names);
        }

        static void capture(Record& r, const VkGraphicsPipelineCreateInfo& info, std::span<const std::string> names)
        {
            for (const auto& s : std::span(info.pStages, info.stageCount))
                stage(r, s, names);
            auto& state = r.state;
            state.renderPass = info.renderPass != VK_NULL_HANDLE;
            state.subpass = info.subpass;
            if (const auto* rendering = extension<VkPipelineRenderingCreateInfo>(
                    info.pNext, VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO))
            {
                state.colors.assign_range(std::span(rendering->pColorAttachmentFormats, rendering->colorAttachmentCount));
                state.depthFormat = rendering->depthAttachmentFormat;
                state.stencilFormat = rendering->stencilAttachmentFormat;
            }
            if (const auto* vi = info.pVertexInputState)
            {
                state.streams.assign_range(std::span(vi->pVertexBindingDescriptions, vi->vertexBindingDescriptionCount));
                state.attributes.assign_range(std::span(vi->pVertexAttributeDescriptions, vi->vertexAttributeDescriptionCount));
            }
            if (info.pInputAssemblyState)
                state.topology = info.pInputAssemblyState->topology;
            if (info.pTessellationState)
                state.patchSize = info.pTessellationState->patchControlPoints;
            if (info.pMultisampleState)
                state.samples = info.pMultisampleState->rasterizationSamples;
            if (info.pRasterizationState)
            {
                state.raster = *info.pRasterizationState;
                state.raster.pNext = nullptr;
            }
            if (info.pDepthStencilState)
            {
                state.depth = *info.pDepthStencilState;
                state.depth.pNext = nullptr;
            }
            if (const auto* blend = info.pColorBlendState)
                state.blend.assign_range(std::span(blend->pAttachments, blend->attachmentCount));
            if (const auto* dynamic = info.pDynamicState)
                state.dynamic.assign_range(std::span(dynamic->pDynamicStates, dynamic->dynamicStateCount));
        }
    };
} // namespace Eugenix::Vulkan::Pipelines
