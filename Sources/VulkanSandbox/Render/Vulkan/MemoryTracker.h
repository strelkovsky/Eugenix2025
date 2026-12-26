#pragma once

#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <source_location>
#include <unordered_map>
#include <vector>

namespace Eugenix::Vulkan::Memory
{
    enum class Kind : uint8_t
    {
        Image, Depth, Buffer, Transfer, Acceleration, Micromap, Descriptor, Count
    };

    constexpr size_t kinds = size_t(Kind::Count);

    constexpr Kind classify(VkBufferUsageFlags usage)
    {
        if (usage & VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR)
            return Kind::Acceleration;
#ifdef VK_EXT_opacity_micromap
        if (usage & VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT)
            return Kind::Micromap;
#endif
#ifdef VK_EXT_descriptor_heap
        if (usage & VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT)
            return Kind::Descriptor;
#endif
        constexpr VkBufferUsageFlags transfer = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        return usage && !(usage & ~transfer) ? Kind::Transfer : Kind::Buffer;
    }

    struct BufferBinding
    {
        VkBuffer buffer;
        VkDeviceSize offset, bytes;
    };

    struct ImageBinding
    {
        VkImage image;
        VkDeviceSize offset, bytes;
    };

    struct Resource
    {
        Kind kind{};
        VkBuffer buffer{};
        VkImage image{};
        VkExtent3D extent{};
        VkBufferUsageFlags usage{};
        std::source_location origin{};
        VkImage alias{}; // Optional second image at the same offset, no additional allocation.
        std::vector<BufferBinding> bindings; // All logical views of a transient buffer block.
        std::vector<ImageBinding> images;
    };

    struct Allocation
    {
        Resource resource;
        uint64_t id{};
        VkDeviceSize bytes{};
        uint32_t type{}, heap{};
        bool local{};
    };

    struct Size
    {
        VkDeviceSize bytes{};
        uint32_t count{};

        void add(VkDeviceSize size)
        {
            bytes += size;
            ++count;
        }

        void remove(VkDeviceSize size)
        {
            bytes -= size;
            --count;
        }
    };

    struct Totals
    {
        Size live, local;
        VkDeviceSize peak{}, localPeak{};
        uint64_t created{}, released{}, bindingChanges{};
        std::array<Size, kinds> groups{};
        std::array<Size, VK_MAX_MEMORY_HEAPS> heaps{};
    };

    struct Snapshot
    {
        Totals totals;
        std::vector<Allocation> allocations;

        // An allocation ID is never reused, even if the driver recycles a handle after resize.
        Size retainedSince(uint64_t marker) const
        {
            Size retained;
            for (const auto& allocation : allocations)
                if (allocation.id > marker)
                    retained.add(allocation.bytes);
            return retained;
        }
    };

    // Each dedicated allocation belongs to exactly one category. AS backing stores are not
    // counted again as geometry; build inputs and scratch buffers are ordinary buffers.
    class Ledger
    {
      public:
        void add(VkDeviceMemory memory, const VkPhysicalDeviceMemoryProperties& properties,
                 const VkMemoryAllocateInfo& info, Resource resource)
        {
            const auto type = info.memoryTypeIndex;
            const auto heap = properties.memoryTypes[type].heapIndex;
            const bool local = (properties.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0;
            const auto size = info.allocationSize;
            auto& t = _totals;
            _live.emplace(memory, Allocation{resource, ++t.created, size, type, heap, local});
            t.live.add(size);
            if (local)
                t.local.add(size);
            t.peak = std::max(t.peak, t.live.bytes);
            t.localPeak = std::max(t.localPeak, t.local.bytes);
            t.groups[size_t(resource.kind)].add(size);
            t.heaps[heap].add(size);
        }

        // Adding a view to a live heap changes its catalog without creating an allocation.
        void addImage(VkDeviceMemory memory, ImageBinding image)
        {
            if (auto it = _live.find(memory); it != _live.end())
            {
                it->second.resource.images.push_back(image);
                ++_totals.bindingChanges;
            }
        }

        void remove(VkDeviceMemory memory)
        {
            const auto found = _live.find(memory);
            if (found == _live.end())
                return;
            const auto& a = found->second;
            auto& t = _totals;
            t.live.remove(a.bytes);
            if (a.local)
                t.local.remove(a.bytes);
            t.groups[size_t(a.resource.kind)].remove(a.bytes);
            t.heaps[a.heap].remove(a.bytes);
            ++t.released;
            _live.erase(found);
        }

        void read(Snapshot& snapshot) const
        {
            if (snapshot.totals.created == _totals.created && snapshot.totals.released == _totals.released &&
                snapshot.totals.bindingChanges == _totals.bindingChanges)
                return;
            snapshot.totals = _totals;
            snapshot.allocations.clear();
            snapshot.allocations.reserve(_live.size());
            for (const auto& item : _live)
                snapshot.allocations.push_back(item.second);
            std::ranges::sort(snapshot.allocations, [](const auto& a, const auto& b)
            {
                return a.bytes == b.bytes ? a.id < b.id : a.bytes > b.bytes;
            });
        }

        const Totals& totals() const { return _totals; }

      private:
        Totals _totals;
        std::unordered_map<VkDeviceMemory, Allocation> _live;
    };

    // The sample registers before prepareSample(), so opening the window later includes startup assets.
    // No object pointers are stored: swapping Buffer wrappers does not affect allocation identity.
    class Tracker
    {
      public:
        static void attach(VkDevice device)
        {
            std::scoped_lock lock(_mutex);
            _devices.try_emplace(device);
        }

        static Totals detach(VkDevice device)
        {
            std::scoped_lock lock(_mutex);
            const auto item = _devices.extract(device);
            return item.empty() ? Totals{} : item.mapped().totals();
        }

        static void allocated(VkDevice device, VkDeviceMemory memory,
                              const VkPhysicalDeviceMemoryProperties& properties,
                              const VkMemoryAllocateInfo& info, Resource resource)
        {
            std::scoped_lock lock(_mutex);
            if (auto it = _devices.find(device); it != _devices.end())
                it->second.add(memory, properties, info, resource);
        }

        static void imageBound(VkDevice device, VkDeviceMemory memory, ImageBinding image)
        {
            std::scoped_lock lock(_mutex);
            if (auto it = _devices.find(device); it != _devices.end())
                it->second.addImage(memory, image);
        }

        static void released(VkDevice device, VkDeviceMemory memory)
        {
            std::scoped_lock lock(_mutex);
            if (auto it = _devices.find(device); it != _devices.end())
                it->second.remove(memory);
        }

        static void read(VkDevice device, Snapshot& snapshot)
        {
            std::scoped_lock lock(_mutex);
            if (auto it = _devices.find(device); it != _devices.end())
                it->second.read(snapshot);
        }

      private:
        inline static std::mutex _mutex;
        inline static std::unordered_map<VkDevice, Ledger> _devices;
    };
} // namespace Eugenix::Vulkan::Memory
