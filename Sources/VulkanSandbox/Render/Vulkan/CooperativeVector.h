#pragma once

#include <algorithm>
#include <cstdio>
#include <vector>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // A cooperativeVector feature bit alone says nothing about the supported arithmetic.
    struct VectorSupport
    {
        uint32_t formats{}, maxWidth{};
        VkShaderStageFlags stages{};
        bool fp16{};

        bool supports(uint32_t width, VkShaderStageFlagBits stage) const
        {
            return fp16 && width && maxWidth >= width && (stages & stage) != 0;
        }
    };

    inline VectorSupport queryVectorSupport(VkInstance instance, VkPhysicalDevice gpu,
                                            PFN_vkGetPhysicalDeviceProperties2 getProperties)
    {
        VkPhysicalDeviceCooperativeVectorPropertiesNV limits{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_VECTOR_PROPERTIES_NV};
        VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &limits};
        getProperties(gpu, &properties);

        const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV>(
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceCooperativeVectorPropertiesNV"));
        uint32_t count{};
        if (!query || query(gpu, &count, nullptr) != VK_SUCCESS || !count)
            return {};

        std::vector<VkCooperativeVectorPropertiesNV> formats(count);
        for (auto& format : formats)
            format.sType = VK_STRUCTURE_TYPE_COOPERATIVE_VECTOR_PROPERTIES_NV;
        if (query(gpu, &count, formats.data()) != VK_SUCCESS)
            return {};
        formats.resize(count);

        // No bias, no transpose. A format that also permits transpose is valid.
        const bool fp16 = std::ranges::any_of(formats, [](const auto& format)
        {
            constexpr auto half = VK_COMPONENT_TYPE_FLOAT16_KHR;
            return format.inputType == half && format.inputInterpretation == half &&
                   format.matrixInterpretation == half && format.resultType == half;
        });
        return {count, limits.maxCooperativeVectorComponents, limits.cooperativeVectorSupportedStages, fp16};
    }

    inline bool supportsFp16Product(VkInstance instance, VkPhysicalDevice gpu, uint32_t width,
                                    VkShaderStageFlagBits stage)
    {
        const auto support = queryVectorSupport(instance, gpu, vkGetPhysicalDeviceProperties2);
        const bool supported = (support.stages & stage) != 0;
        std::printf("Cooperative vector | %u formats | %s %s | max width %u | FP16 product %s\n",
                    support.formats, stage == VK_SHADER_STAGE_FRAGMENT_BIT ? "fragment" : "compute", supported ? "yes" : "no",
                    support.maxWidth, support.fp16 ? "yes" : "no");
        return support.supports(width, stage);
    }
} // namespace Eugenix::Vulkan
