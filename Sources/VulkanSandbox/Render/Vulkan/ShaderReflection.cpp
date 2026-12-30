#include "ShaderReflection.h"

#include "PipelineCatalog.h"
#define SPIRV_REFLECT_DISABLE_CPP_BINDINGS
#include <spirv_reflect.h>
#include <algorithm>
#include <format>

namespace Eugenix::Vulkan
{
    namespace
    {
        struct ReflectionModule
        {
            SpvReflectShaderModule module{};
            ~ReflectionModule() { spvReflectDestroyShaderModule(&module); }
        };

        void locations(std::vector<ShaderReflection::Location>& result, SpvReflectInterfaceVariable** variables,
                       uint32_t count)
        {
            for (const auto* var : std::span(variables, count))
                if (var->location != UINT32_MAX && !(var->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN))
                    result.push_back({var->location, VkFormat(var->format)});
            std::ranges::sort(result, {}, &ShaderReflection::Location::location);
        }

        VkDescriptorType shaderType(VkDescriptorType type)
        {
            if (type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
                return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            if (type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC)
                return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            return type;
        }
    }

    Result<ShaderReflection> reflectShader(std::span<const uint32_t> words)
    {
        if (words.size() < 5 || words.front() != 0x07230203u || !words[3] || words[4])
            return fail(ErrorKind::Asset, "Invalid SPIR-V header");
        for (size_t i = 5; i < words.size();)
        {
            const size_t count = words[i] >> 16;
            if (!count || count > words.size() - i)
                return fail(ErrorKind::Asset, "Invalid SPIR-V instruction length");
            i += count;
        }

        ReflectionModule owner;
        const auto status = spvReflectCreateShaderModule2(SPV_REFLECT_MODULE_FLAG_NO_COPY, words.size_bytes(),
                                                          words.data(), &owner.module);
        if (status != SPV_REFLECT_RESULT_SUCCESS)
            return fail(ErrorKind::Asset, std::format("SPIRV-Reflect failed ({})", int(status)));
        const auto* entry = spvReflectGetEntryPoint(&owner.module, "main");
        if (!entry || !entry->shader_stage)
            return fail(ErrorKind::Asset, "Missing or unsupported SPIR-V entry point 'main'");

        ShaderReflection result;
        result.codeBytes = words.size_bytes();
        result.stage = VkShaderStageFlagBits(entry->shader_stage);
        if (result.stage == VK_SHADER_STAGE_VERTEX_BIT)
        {
            // Only prune attributes when each user input occupies exactly one known location.
            result.simpleVertexInputs = true;
            for (const auto* input : std::span(entry->input_variables, entry->input_variable_count))
            {
                if (input->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN)
                    continue;
                if (input->location == UINT32_MAX || input->member_count || input->array.dims_count ||
                    input->numeric.matrix.column_count || input->numeric.scalar.width != 32 ||
                    input->format == SPV_REFLECT_FORMAT_UNDEFINED)
                {
                    result.simpleVertexInputs = false;
                    break;
                }
            }
        }
        locations(result.inputs, entry->input_variables, entry->input_variable_count);
        locations(result.outputs, entry->output_variables, entry->output_variable_count);
        for (const auto& set : std::span(entry->descriptor_sets, entry->descriptor_set_count))
            for (const auto* b : std::span(set.bindings, set.binding_count))
                result.resources.push_back({b->set, b->binding, b->count, VkDescriptorType(b->descriptor_type),
                                            b->name ? b->name : ""});

        if (entry->used_push_constant_count)
        {
            const auto* block = spvReflectGetEntryPointPushConstantBlock(&owner.module, "main", nullptr);
            if (!block || block->offset >= block->size)
                return fail(ErrorKind::Asset, "Invalid push constant block");
            // SPIRV-Reflect includes the leading offset and trailing alignment in the block size.
            uint32_t end = 0;
            for (const auto& member : std::span(block->members, block->member_count))
                end = std::max(end, member.offset + member.size);
            if (end <= block->offset)
                return fail(ErrorKind::Asset, "Empty push constant range");
            result.pushOffset = block->offset;
            result.pushBytes = end - block->offset;
        }
        return result;
    }

    Status ShaderReflection::validate(const Pipelines::Layout& base, const Pipelines::Layout* extra,
                                      const VkShaderDescriptorSetAndBindingMappingInfoEXT* mapping,
                                      std::span<const VkVertexInputAttributeDescription> attributes) const
    {
        for (const auto& resource : resources)
        {
            auto matches = [&](const Pipelines::Binding& b) {
                return b.set == resource.set && b.slot == resource.binding && (b.stages & stage);
            };
            const auto& bindings = resource.set && extra && !mapping ? extra->bindings : base.bindings;
            const auto it = std::ranges::find_if(bindings, matches);
            if (it == bindings.end())
                return fail(ErrorKind::InvalidState, std::format("set {} binding {} ({}) missing or invisible to stage {:#x}",
                            resource.set, resource.binding, resource.name, uint32_t(stage)));
            if (shaderType(it->type) != resource.type || resource.count > it->count)
                return fail(ErrorKind::InvalidState, std::format(
                    "set {} binding {} ({}) needs type {} count {}, layout has type {} count {}",
                    resource.set, resource.binding, resource.name, int(resource.type), resource.count, int(it->type), it->count));

            if (mapping && !std::ranges::any_of(std::span(mapping->pMappings, mapping->mappingCount), [&](const auto& m) {
                    return m.descriptorSet == resource.set && resource.binding >= m.firstBinding &&
                           resource.binding - m.firstBinding < m.bindingCount;
                }))
                return fail(ErrorKind::InvalidState, std::format("set {} binding {} has no heap mapping",
                                                                resource.set, resource.binding));
        }

        const auto& push = base.push;
        if (pushBytes && (!(push.stageFlags & stage) || pushOffset < push.offset ||
                          uint64_t(pushOffset) + pushBytes > uint64_t(push.offset) + push.size))
            return fail(ErrorKind::InvalidState, std::format("Push constants [{}..{}) outside pipeline range [{}..{})",
                        pushOffset, pushOffset + pushBytes, push.offset, push.offset + push.size));

        if (stage == VK_SHADER_STAGE_VERTEX_BIT)
            for (const auto& input : inputs)
                if (!std::ranges::contains(attributes, input.location, &VkVertexInputAttributeDescription::location))
                    return fail(ErrorKind::InvalidState, std::format("Missing vertex input location {}", input.location));
        return {};
    }
} // namespace Eugenix::Vulkan
