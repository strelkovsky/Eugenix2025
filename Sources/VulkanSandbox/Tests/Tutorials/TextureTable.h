#pragma once

#include "Render/Vulkan/Texture.h"
#include <algorithm>
#include <span>
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // One static descriptor array at set 1. Set 0 and the push range remain compatible with Renderer.
    struct TextureTable
    {
        VkPipelineLayout layout{};
        VkDescriptorSetLayout setLayout{};
        VkDescriptorPool pool{};
        VkDescriptorSet set{};
        uint32_t size{};

        static bool supported(VkPhysicalDevice device, uint32_t capacity)
        {
            VkPhysicalDeviceDescriptorIndexingProperties indexing{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &indexing;
            vkGetPhysicalDeviceProperties2(device, &props);
            const auto& limits = props.properties.limits;
            // Set 0 already declares 11 combined samplers, six buffers and one storage image.
            const auto samplers =
                std::min({limits.maxPerStageDescriptorSamplers, limits.maxPerStageDescriptorSampledImages,
                          limits.maxDescriptorSetSamplers, limits.maxDescriptorSetSampledImages,
                          indexing.maxPerStageDescriptorUpdateAfterBindSamplers,
                          indexing.maxPerStageDescriptorUpdateAfterBindSampledImages,
                          indexing.maxDescriptorSetUpdateAfterBindSamplers,
                          indexing.maxDescriptorSetUpdateAfterBindSampledImages});
            return limits.maxBoundDescriptorSets >= 2 && capacity + 11ull <= samplers &&
                   capacity + 18ull <=
                       std::min(limits.maxPerStageResources, indexing.maxPerStageUpdateAfterBindResources);
        }

        Result<> init(VkDevice device, VkDescriptorSetLayout base, VkPushConstantRange range,
                      VkSampler sampler, std::span<Texture* const> textures, uint32_t capacity)
        {
            if (textures.empty() || textures.size() > capacity || layout)
                return fail(ErrorKind::Initialization, "Invalid static texture table");

            VkDescriptorSetLayoutBinding array{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, capacity,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
            VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            ci.bindingCount = 1;
            ci.pBindings = &array;
            EX_TRY(checkResult(vkCreateDescriptorSetLayout(device, &ci, nullptr, &setLayout),
                               "Texture table layout"));

            const VkDescriptorSetLayout layouts[] = {base, setLayout};
            VkPipelineLayoutCreateInfo pipeline{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pipeline.setLayoutCount = 2;
            pipeline.pSetLayouts = layouts;
            pipeline.pushConstantRangeCount = 1;
            pipeline.pPushConstantRanges = &range;
            EX_TRY(checkResult(vkCreatePipelineLayout(device, &pipeline, nullptr, &layout),
                               "Texture pipeline layout"));

            VkDescriptorPoolSize descriptors{array.descriptorType, capacity};
            VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            poolInfo.maxSets = 1;
            poolInfo.poolSizeCount = 1;
            poolInfo.pPoolSizes = &descriptors;
            EX_TRY(
                checkResult(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "Texture table pool"));
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool = pool;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &setLayout;
            EX_TRY(checkResult(vkAllocateDescriptorSets(device, &alloc, &set), "Texture table descriptors"));

            // Fill the tail with a valid image, avoiding partially-bound/runtime array requirements.
            std::vector<VkDescriptorImageInfo> images;
            images.reserve(capacity);
            for (const auto* texture : textures)
                images.push_back({sampler, texture->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
            images.resize(capacity, images.front());
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = set;
            write.descriptorCount = capacity;
            write.descriptorType = array.descriptorType;
            write.pImageInfo = images.data();
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
            size = uint32_t(textures.size());
            return {};
        }

        void bind(VkCommandBuffer cmd) const
        {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &set, 0, nullptr);
        }

        void destroy(VkDevice device)
        {
            vkDestroyDescriptorPool(device, pool, nullptr);
            vkDestroyPipelineLayout(device, layout, nullptr);
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
            *this = {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
