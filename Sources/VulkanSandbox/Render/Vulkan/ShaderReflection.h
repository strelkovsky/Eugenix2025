#pragma once

#include "Result.h"

#include <span>
#include <vector>

namespace Eugenix::Vulkan
{
    namespace Pipelines { struct Layout; }

    struct ShaderReflection
    {
        struct Resource
        {
            uint32_t set{}, binding{}, count{};
            VkDescriptorType type{};
            std::string name;
        };

        struct Location
        {
            uint32_t location{};
            VkFormat format{};
        };

        VkShaderStageFlagBits stage{};
        std::vector<Resource> resources;
        std::vector<Location> inputs, outputs;
        uint32_t pushOffset{}, pushBytes{};
        size_t codeBytes{};
        bool simpleVertexInputs{};

        Status validate(const Pipelines::Layout& base, const Pipelines::Layout* extra,
                        const VkShaderDescriptorSetAndBindingMappingInfoEXT* mapping,
                        std::span<const VkVertexInputAttributeDescription> attributes) const;
    };

    [[nodiscard]] Result<ShaderReflection> reflectShader(std::span<const uint32_t> words);
} // namespace Eugenix::Vulkan
