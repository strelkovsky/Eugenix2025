#pragma once

#include <deque>
#include "Buffer.h"
#include "GraphBufferAllocation.h"
#include "GraphHeapLayout.h"

namespace Eugenix::Vulkan
{
    // One instance per fenced frame slot. Individual wrappers always own their
    // VkBuffer, but only independent buffers own the VkDeviceMemory they use.
    class TransientBufferPool
    {
      public:
        TransientBufferPool() = default;
        TransientBufferPool(const TransientBufferPool&) = delete;
        TransientBufferPool& operator=(const TransientBufferPool&) = delete;
        ~TransientBufferPool() { clear(); }

        void clear()
        {
            _buffers.clear();
            _block.reset();
            _requests.clear();
            _layout = {};
            _allocations.reset();
        }

        bool matches(const std::vector<GraphTransientBuffer>& requests, bool reuse) const
        {
            return _reuse == reuse && _requests == requests;
        }

        const std::vector<GraphTransientBuffer>& requests() const { return _requests; }
        const GraphBufferAllocation& layout() const { return _layout; }
        const GraphHeapSnapshot& allocationLayout() const { return _allocations; }
        size_t allocations() const { return _block.handle() ? 1 : _buffers.size(); }

        Buffer* find(size_t slot)
        {
            for (size_t i = 0; i < _requests.size(); ++i)
                if (_requests[i].slot == slot)
                    return &_buffers[i];
            return nullptr;
        }

        // Rebuild only after this slot's fence, never while a recorded draw uses its buffers.
        Result<> rebuild(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                         const std::vector<GraphTransientBuffer>& requests, bool reuse, auto&& beforeAllocate,
                         std::source_location origin = std::source_location::current())
        {
            clear();
            auto status = build(device, properties, requests, reuse, beforeAllocate, origin);
            if (!status)
                clear();
            return status;
        }

      private:
        Result<> build(VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                       const std::vector<GraphTransientBuffer>& requests, bool reuse, auto&& beforeAllocate,
                       std::source_location origin)
        {
            _reuse = reuse;
            if (requests.empty())
                return {};

            std::vector<VkMemoryRequirements> requirements;
            std::vector<VkBool32> dedicated;
            VkMemoryRequirements block{};
            block.memoryTypeBits = UINT32_MAX;
            VkBufferUsageFlags usage{};
            for (const auto& request : requests)
            {
                auto& buffer = _buffers.emplace_back();
                usage |= request.usage;
                ResourceRequirements req;
                EX_ASSIGN(req, buffer.create(device, request.bytes, request.usage, true));
                requirements.push_back(req.memory);
                dedicated.push_back(req.dedicated);
                block.memoryTypeBits &= req.memory.memoryTypeBits;
            }

            EX_ASSIGN(_layout, GraphBufferAllocation::pack(requests, requirements, reuse));
            constexpr auto local = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            const bool shared = !std::ranges::contains(dedicated, VK_TRUE) && _layout.bytes <= _layout.separate &&
                                findMemoryType(properties, block.memoryTypeBits, local);
            beforeAllocate(shared ? _layout.bytes : _layout.separate);
            if (shared)
            {
                block.size = _layout.bytes;
                Memory::Resource resource{.kind = Memory::Kind::Buffer, .buffer = _buffers.front().handle(),
                                          .usage = usage, .origin = origin};
                for (size_t i = 0; i < requests.size(); ++i)
                    resource.bindings.push_back({_buffers[i].handle(), _layout.offsets[i], requests[i].bytes});
                EX_TRY(_block.allocate(device, properties, block, local, std::move(resource)));
            }
            else
            {
                _layout.handoffs.clear();
                _layout.offsets.assign(requests.size(), 0);
                _layout.bytes = _layout.separate;
            }

            for (size_t i = 0; i < requests.size(); ++i)
            {
                auto& buffer = _buffers[i];
                if (!shared)
                {
                    const Memory::Resource resource{.kind = Memory::Kind::Buffer, .buffer = buffer.handle(),
                                                    .usage = buffer.usage(), .origin = origin};
                    EX_TRY(buffer._allocation.allocate(device, properties, requirements[i], local,
                                                       resource, dedicated[i] != 0));
                }
                EX_TRY(buffer.bind(shared ? _block : buffer._allocation, requirements[i], _layout.offsets[i]));
            }
            auto allocations = std::make_shared<GraphHeapLayout>();
            if (shared)
            {
                const auto maxAlign = std::ranges::max_element(requirements, {}, &VkMemoryRequirements::alignment);
                allocations->push_back({0, _layout.bytes, maxAlign->alignment});
            }
            else
                for (const auto& req : requirements)
                    allocations->push_back({0, req.size, req.alignment});
            _allocations = std::move(allocations);
            _requests = requests;
            return {};
        }

        DeviceAllocation _block;
        bool _reuse{};
        std::deque<Buffer> _buffers;
        std::vector<GraphTransientBuffer> _requests;
        GraphBufferAllocation _layout;
        GraphHeapSnapshot _allocations;
    };
} // namespace Eugenix::Vulkan
