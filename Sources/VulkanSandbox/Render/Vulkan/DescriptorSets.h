#pragma once

#include "Buffer.h"
#include "DescriptorCache.h"
#include <deque>
#include <span>

namespace Eugenix::Vulkan
{
    namespace Pipelines { struct Layout; }

    // One layout, with independently resettable pools for identical sets.
    class DescriptorSets
    {
      public:
        DescriptorSets() = default;
        DescriptorSets(const DescriptorSets&) = delete;
        DescriptorSets& operator=(const DescriptorSets&) = delete;
        ~DescriptorSets() { reset(); }

        Status init(VkDevice device, const VkAllocationCallbacks* allocator,
                    std::span<const VkDescriptorSetLayoutBinding> bindings, uint32_t capacity, uint32_t pools = 1,
                    Pipelines::Layout* description = nullptr, uint32_t setIndex = 0);
        VkDescriptorSetLayout layout() const { return _layout; }
        Result<VkDescriptorSet> allocate(uint32_t slot = 0);
        // Call only after all submissions using this pool have completed.
        Status recycle(uint32_t slot);
        void reset();

        static void bind(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipelineLayout layout,
                         uint32_t index, VkDescriptorSet set, std::span<const uint32_t> offsets = {});

      private:
        struct Pool
        {
            VkDescriptorPool handle{};
            uint32_t used{};
        };

        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkDescriptorSetLayout _layout{};
        uint32_t _capacity{};
        std::vector<Pool> _pools;
    };

    // Persistent set 0 for one vertex UBO per frame, optionally with a fragment texture.
    class UniformBindings
    {
      public:
        Status init(const VulkanDeviceInfo& vk, uint32_t frames, VkDeviceSize bytes,
                    Pipelines::Layout& description, VkDescriptorImageInfo image = {});
        VkDescriptorSetLayout layout() const { return _sets.layout(); }
        Buffer& buffer(uint32_t slot) { return _buffers[slot]; }
        void bind(VkCommandBuffer cmd, VkPipelineLayout layout, uint32_t slot) const;
        void reset();

      private:
        std::deque<Buffer> _buffers;
        DescriptorSets _sets;
        std::vector<VkDescriptorSet> _handles;
    };

    // The sandbox draw ABI is shared by graphics and compute. Cache entries live for one recording.
    class DrawBindings
    {
      public:
        struct Update
        {
            bool hit{}, bound{};
        };

        ~DrawBindings() { reset(); }
        static void describeHeap(Pipelines::Layout& description, uint32_t pushBytes);
        Status init(const VulkanDeviceInfo& vk, uint32_t frames, uint32_t capacity, uint32_t pushBytes,
                    bool extended, Pipelines::Layout& description);
        VkDescriptorSetLayout setLayout() const { return _sets.layout(); }
        VkPipelineLayout layout() const { return _layout; }
        Status begin(uint32_t slot);
        Result<Update> bind(VkCommandBuffer cmd, VkPipelineBindPoint point, const DescriptorKey& key,
                            uint32_t offset, bool cache);
        void reset();

      private:
        Result<VkDescriptorSet> createSet(const DescriptorKey& key);

        DescriptorSets _sets;
        DescriptorCache _cache;
        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkPipelineLayout _layout{};
        uint32_t _slot = UINT32_MAX;
        bool _extended{};
    };
} // namespace Eugenix::Vulkan
