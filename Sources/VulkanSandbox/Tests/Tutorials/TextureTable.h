#pragma once

#include "Render/Vulkan/Texture.h"
#include "Render/Vulkan/PipelineCatalog.h"
#include <algorithm>
#include <span>
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // Immutable descriptor arrays at set 1. Switching AF levels never edits an in-flight set.
    struct TextureTable
    {
        VkPipelineLayout layout{};
        Pipelines::Layout description;
        VkDescriptorSetLayout setLayout{};
        VkDescriptorPool pool{};
        uint32_t size{};

        struct Filter
        {
            VkSampler repeat{}, clamp{};
            VkDescriptorSet set{};
        };
        std::vector<Filter> filters;
        uint32_t level{};

        // Viewer only. Level zero borrows the renderer's trilinear samplers.
        // Ordinary bindings use the same pairs even if bindless is unavailable.
        Result<> prepareFilters(VkDevice device, VkSampler repeat, VkSampler clamp, float limit)
        {
            filters.push_back({repeat, clamp});
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.minFilter = info.magFilter = VK_FILTER_LINEAR;
            info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            info.maxLod = VK_LOD_CLAMP_NONE;
            info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            info.anisotropyEnable = VK_TRUE;
            for (unsigned af = 2; af <= 16 && float(af) <= limit; af *= 2)
            {
                auto& pair = filters.emplace_back();
                info.maxAnisotropy = float(af);
                info.addressModeU = info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
                EX_TRY(checkResult(vkCreateSampler(device, &info, nullptr, &pair.repeat), "Material repeat sampler"));
                info.addressModeU = info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                EX_TRY(checkResult(vkCreateSampler(device, &info, nullptr, &pair.clamp), "Material clamp sampler"));
            }
            return {};
        }

        VkSampler materialFilter(bool repeat) const
        {
            const auto& pair = filters[level];
            return repeat || !pair.clamp ? pair.repeat : pair.clamp;
        }

        static bool supported(VkPhysicalDevice device, uint32_t capacity, bool localShadowBinding = false)
        {
            VkPhysicalDeviceDescriptorIndexingProperties indexing{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            props.pNext = &indexing;
            vkGetPhysicalDeviceProperties2(device, &props);
            const auto& limits = props.properties.limits;
            // Set 0 also declares six buffers and one storage image.
            const auto baseSamplers = localShadowBinding ? 14ull : 11ull;
            const auto samplers =
                std::min({limits.maxPerStageDescriptorSamplers, limits.maxPerStageDescriptorSampledImages,
                          limits.maxDescriptorSetSamplers, limits.maxDescriptorSetSampledImages,
                          indexing.maxPerStageDescriptorUpdateAfterBindSamplers,
                          indexing.maxPerStageDescriptorUpdateAfterBindSampledImages,
                          indexing.maxDescriptorSetUpdateAfterBindSamplers,
                          indexing.maxDescriptorSetUpdateAfterBindSampledImages});
            return limits.maxBoundDescriptorSets >= 2 && capacity + baseSamplers <= samplers &&
                   capacity + baseSamplers + 7 <=
                       std::min(limits.maxPerStageResources, indexing.maxPerStageUpdateAfterBindResources);
        }

        Result<> init(VkDevice device, VkDescriptorSetLayout base, VkPushConstantRange range,
                      VkSampler sampler, std::span<Texture* const> textures, uint32_t capacity,
                      VkAccelerationStructureKHR scene = {}, VkSampler clampSampler = {})
        {
            if (textures.empty() || textures.size() > capacity || layout)
                return fail(ErrorKind::Initialization, "Invalid static texture table");

            VkDescriptorSetLayoutBinding array{
                0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, capacity,
                VkShaderStageFlags(scene ? VK_SHADER_STAGE_COMPUTE_BIT : VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
            VkDescriptorSetLayoutBinding entries[] = {
                array,
                {1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
            VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            ci.bindingCount = scene ? 2 : 1;
            ci.pBindings = entries;
            description.addSet(1, ci);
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

            if (filters.empty())
                filters.push_back({sampler, clampSampler});
            const auto count = uint32_t(filters.size());
            VkDescriptorPoolSize descriptors[] = {{array.descriptorType, capacity * count},
                                                  {entries[1].descriptorType, 1}};
            VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            poolInfo.maxSets = count;
            poolInfo.poolSizeCount = ci.bindingCount;
            poolInfo.pPoolSizes = descriptors;
            EX_TRY(
                checkResult(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "Texture table pool"));
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool = pool;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &setLayout;
            for (auto& pair : filters)
            {
                EX_TRY(checkResult(vkAllocateDescriptorSets(device, &alloc, &pair.set), "Texture table descriptors"));

                // Fill the tail with a valid image, avoiding partially-bound/runtime array requirements.
                std::vector<VkDescriptorImageInfo> images;
                images.reserve(capacity);
                for (const auto* texture : textures)
                {
                    const auto filter = pair.clamp && !texture->repeat ? pair.clamp : pair.repeat;
                    images.push_back({filter, texture->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
                }
                images.resize(capacity, images.front());
                VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                write.dstSet = pair.set;
                write.descriptorCount = capacity;
                write.descriptorType = array.descriptorType;
                write.pImageInfo = images.data();
                vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
                if (scene)
                {
                    VkWriteDescriptorSetAccelerationStructureKHR acceleration{
                        VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
                    acceleration.accelerationStructureCount = 1;
                    acceleration.pAccelerationStructures = &scene;
                    write.pNext = &acceleration;
                    write.dstBinding = 1;
                    write.descriptorCount = 1;
                    write.descriptorType = entries[1].descriptorType;
                    write.pImageInfo = nullptr;
                    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
                }
            }
            size = uint32_t(textures.size());
            return {};
        }

        void bind(VkCommandBuffer cmd, VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS) const
        {
            vkCmdBindDescriptorSets(cmd, point, layout, 1, 1, &filters[level].set, 0, nullptr);
        }

        void destroy(VkDevice device)
        {
            vkDestroyDescriptorPool(device, pool, nullptr);
            vkDestroyPipelineLayout(device, layout, nullptr);
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
            for (size_t i = 1; i < filters.size(); ++i)
            {
                vkDestroySampler(device, filters[i].repeat, nullptr);
                vkDestroySampler(device, filters[i].clamp, nullptr);
            }
            *this = {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
