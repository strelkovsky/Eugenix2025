#include "DescriptorSets.h"

#include "DeviceInfo.h"
#include "Pipeline.h"
#include "PipelineCatalog.h"
#include <array>

namespace Eugenix::Vulkan
{
    Status DescriptorSets::init(VkDevice device, const VkAllocationCallbacks* allocator,
                                std::span<const VkDescriptorSetLayoutBinding> bindings,
                                uint32_t capacity, uint32_t pools, Pipelines::Layout* description,
                                uint32_t setIndex)
    {
        if (_layout || !device || bindings.empty() || !capacity || !pools)
            return fail(ErrorKind::InvalidState, "Invalid descriptor pool configuration");

        std::vector<VkDescriptorPoolSize> sizes;
        for (const auto& binding : bindings)
        {
            auto it = std::ranges::find(sizes, binding.descriptorType, &VkDescriptorPoolSize::type);
            if (it == sizes.end())
                it = sizes.emplace(sizes.end(), VkDescriptorPoolSize{binding.descriptorType, 0});
            if (!binding.descriptorCount || binding.descriptorCount > (UINT32_MAX - it->descriptorCount) / capacity)
                return fail(ErrorKind::InvalidState, "Invalid descriptor count");
            it->descriptorCount += binding.descriptorCount * capacity;
        }

        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        info.bindingCount = uint32_t(bindings.size());
        info.pBindings = bindings.data();
        VkDescriptorSetLayout layout{};
        EX_TRY(checkResult(vkCreateDescriptorSetLayout(device, &info, allocator, &layout), "vkCreateDescriptorSetLayout"));
        _device = device;
        _allocator = allocator;
        _layout = layout;
        _capacity = capacity;

        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = capacity;
        poolInfo.poolSizeCount = uint32_t(sizes.size());
        poolInfo.pPoolSizes = sizes.data();
        _pools.reserve(pools);
        for (uint32_t i = 0; i < pools; ++i)
        {
            VkDescriptorPool handle{};
            auto status = checkResult(vkCreateDescriptorPool(device, &poolInfo, allocator, &handle), "vkCreateDescriptorPool");
            if (!status)
            {
                reset();
                return status;
            }
            _pools.push_back({handle});
        }
        if (description)
        {
            *description = {};
            description->addSet(setIndex, info);
        }
        return {};
    }

    Result<VkDescriptorSet> DescriptorSets::allocate(uint32_t slot)
    {
        if (slot >= _pools.size())
            return fail(ErrorKind::InvalidState, "Invalid descriptor pool slot");
        auto& pool = _pools[slot];
        if (pool.used >= _capacity)
            return fail(ErrorKind::InvalidState, "Descriptor pool capacity exceeded");

        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = pool.handle;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &_layout;
        VkDescriptorSet set{};
        EX_TRY(checkResult(vkAllocateDescriptorSets(_device, &alloc, &set), "vkAllocateDescriptorSets"));
        ++pool.used;
        return set;
    }

    Status DescriptorSets::recycle(uint32_t slot)
    {
        if (slot >= _pools.size())
            return fail(ErrorKind::InvalidState, "Invalid descriptor pool slot");
        auto& pool = _pools[slot];
        EX_TRY(checkResult(vkResetDescriptorPool(_device, pool.handle, 0), "vkResetDescriptorPool"));
        pool.used = 0;
        return {};
    }

    void DescriptorSets::bind(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipelineLayout layout,
                              uint32_t index, VkDescriptorSet set, std::span<const uint32_t> offsets)
    {
        vkCmdBindDescriptorSets(cmd, point, layout, index, 1, &set, uint32_t(offsets.size()), offsets.data());
    }

    void DescriptorSets::reset()
    {
        for (const auto& pool : _pools)
            vkDestroyDescriptorPool(_device, pool.handle, _allocator);
        _pools.clear();
        if (_layout)
            vkDestroyDescriptorSetLayout(_device, _layout, _allocator);
        _layout = {};
        _capacity = 0;
        _device = {};
        _allocator = nullptr;
    }

    Status UniformBindings::init(const VulkanDeviceInfo& vk, uint32_t frames, VkDeviceSize bytes,
                                 Pipelines::Layout& description, VkDescriptorImageInfo image)
    {
        if (!bytes || bool(image.sampler) != bool(image.imageView))
            return fail(ErrorKind::InvalidState, "Invalid frame uniform or texture");

        const VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT}};
        const uint32_t count = image.imageView ? 2 : 1;
        EX_TRY(_sets.init(vk.device, vk.allocator, {bindings, count}, frames, 1, &description));
        for (uint32_t i = 0; i < frames; ++i)
        {
            auto& buffer = _buffers.emplace_back();
            auto status = buffer.init(vk, bytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
            if (!status)
            {
                reset();
                return status;
            }
            auto set = _sets.allocate();
            if (!set)
            {
                reset();
                return std::unexpected(std::move(set.error()));
            }
            _handles.push_back(*set);
            const auto info = buffer.descriptor();
            VkWriteDescriptorSet writes[2]{};
            for (uint32_t j = 0; j < count; ++j)
            {
                writes[j].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[j].dstSet = *set;
                writes[j].dstBinding = j;
                writes[j].descriptorType = bindings[j].descriptorType;
                writes[j].descriptorCount = 1;
            }
            writes[0].pBufferInfo = &info;
            writes[1].pImageInfo = &image;
            vkUpdateDescriptorSets(vk.device, count, writes, 0, nullptr);
        }
        return {};
    }

    void UniformBindings::bind(VkCommandBuffer cmd, VkPipelineLayout layout, uint32_t slot) const
    {
        DescriptorSets::bind(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, _handles[slot]);
    }

    void UniformBindings::reset()
    {
        _handles.clear();
        _sets.reset();
        _buffers.clear();
    }

    static constexpr VkDescriptorType descriptorType(uint32_t slot)
    {
        if (slot == 0)
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        if (slot == 14)
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        if (slot <= 4)
            return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        if (slot == 12)
            return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }

    static std::array<VkDescriptorSetLayoutBinding, 18> drawEntries()
    {
        std::array<VkDescriptorSetLayoutBinding, 18> entries{};
        for (uint32_t i = 0; i < entries.size(); ++i)
        {
            entries[i].binding = i;
            entries[i].descriptorCount = i == 13 ? 4 : 1;
            entries[i].stageFlags = i >= 15 ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_ALL;
            entries[i].descriptorType = descriptorType(i);
        }
        return entries;
    }

    void DrawBindings::describeHeap(Pipelines::Layout& description, uint32_t pushBytes)
    {
        const auto entries = drawEntries();
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        info.bindingCount = 15;
        info.pBindings = entries.data();
        description = {};
        description.push = {VK_SHADER_STAGE_ALL, 0, pushBytes};
        description.addSet(0, info);
    }

    Status DrawBindings::init(const VulkanDeviceInfo& vk, uint32_t frames, uint32_t capacity, uint32_t pushBytes,
                              bool extended, Pipelines::Layout& description)
    {
        if (!pushBytes || pushBytes % 4 || pushBytes > vk.properties.limits.maxPushConstantsSize)
            return fail(ErrorKind::InvalidState, "Invalid draw push constant size");
        const auto entries = drawEntries();
        const uint32_t count = extended ? 18 : 15;
        EX_TRY(_sets.init(vk.device, vk.allocator, {entries.data(), count}, capacity, frames, &description));
        const VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, pushBytes};
        auto layout = CreatePipelineLayout(vk.device, vk.allocator, {_sets.layout()}, {range});
        if (!layout)
        {
            _sets.reset();
            return std::unexpected(std::move(layout.error()));
        }
        _layout = *layout;
        _device = vk.device;
        _allocator = vk.allocator;
        _extended = extended;
        description.push = range;
        return {};
    }

    Status DrawBindings::begin(uint32_t slot)
    {
        _slot = UINT32_MAX;
        _cache.reset();
        EX_TRY(_sets.recycle(slot));
        _slot = slot;
        return {};
    }

    Result<VkDescriptorSet> DrawBindings::createSet(const DescriptorKey& key)
    {
        for (uint32_t i = 9; i < 12; ++i)
            if (bool(key.images[i].imageView) != bool(key.images[8].imageView))
                return fail(ErrorKind::InvalidState, "Incomplete descriptor image table");

        VkDescriptorSet set{};
        EX_ASSIGN(set, _sets.allocate(_slot));
        VkWriteDescriptorSet writes[18]{};
        uint32_t count = 0;
        auto write = [&](uint32_t slot, uint32_t length = 1) -> VkWriteDescriptorSet&
        {
            auto& w = writes[count++];
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = set;
            w.dstBinding = slot;
            w.descriptorCount = length;
            w.descriptorType = descriptorType(slot);
            return w;
        };
        for (uint32_t i = 0; i < 5; ++i)
            if (key.buffers[i].buffer)
                write(i).pBufferInfo = &key.buffers[i];
        for (uint32_t i = 0; i < 8; ++i)
            if (key.images[i].imageView)
                write(i + 5).pImageInfo = &key.images[i];
        if (key.images[8].imageView)
            write(13, 4).pImageInfo = &key.images[8];
        if (key.buffers[5].buffer)
            write(14).pBufferInfo = &key.buffers[5];
        for (uint32_t i = 12; i < std::size(key.images); ++i)
            if (key.images[i].imageView)
                write(i + 3).pImageInfo = &key.images[i];
        vkUpdateDescriptorSets(_device, count, writes, 0, nullptr);
        return set;
    }

    Result<DrawBindings::Update> DrawBindings::bind(VkCommandBuffer cmd, VkPipelineBindPoint point,
                                                   const DescriptorKey& key, uint32_t offset, bool cache)
    {
        if (!cmd || _slot == UINT32_MAX || !key.buffers[0].buffer)
            return fail(ErrorKind::InvalidState, "Missing draw bindings");
        if (!_extended && (key.images[12].imageView || key.images[13].imageView || key.images[14].imageView))
            return fail(ErrorKind::InvalidState, "Extended image binding requires the extended layout");
        if (!cache)
            _cache.reset();
        auto set = cache ? _cache.find(key) : VK_NULL_HANDLE;
        Update result{set != VK_NULL_HANDLE, true};
        if (!set)
        {
            EX_ASSIGN(set, createSet(key));
            if (cache)
                _cache.insert(key, set);
        }
        if (cache)
            result.bound = _cache.bind(point, set, offset);
        if (result.bound)
            DescriptorSets::bind(cmd, point, _layout, 0, set, {&offset, 1});
        return result;
    }

    void DrawBindings::reset()
    {
        _slot = UINT32_MAX;
        _cache.reset();
        if (_layout)
            vkDestroyPipelineLayout(_device, _layout, _allocator);
        _layout = {};
        _sets.reset();
        _device = {};
        _allocator = nullptr;
    }
} // namespace Eugenix::Vulkan
