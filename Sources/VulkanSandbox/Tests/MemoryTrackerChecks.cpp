#include "Render/Vulkan/MemoryTracker.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Memory;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

int main()
{
    constexpr auto copy = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    static_assert(classify(copy) == Kind::Transfer);
    static_assert(classify(copy | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) == Kind::Buffer);
    static_assert(classify(copy | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR) == Kind::Acceleration);
#ifdef VK_EXT_opacity_micromap
    static_assert(classify(copy | VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT) == Kind::Micromap);
#endif
#ifdef VK_EXT_descriptor_heap
    static_assert(classify(copy | VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT) == Kind::Descriptor);
#endif

    VkPhysicalDeviceMemoryProperties props{};
    props.memoryHeapCount = 2;
    props.memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    props.memoryTypeCount = 3;
    props.memoryTypes[0] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0};
    props.memoryTypes[1] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, 0};
    props.memoryTypes[2] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, 1};

    const auto device = reinterpret_cast<VkDevice>(uintptr_t(10));
    const auto other = reinterpret_cast<VkDevice>(uintptr_t(11));
    const auto a = reinterpret_cast<VkDeviceMemory>(uintptr_t(1));
    const auto b = reinterpret_cast<VkDeviceMemory>(uintptr_t(2));
    const auto c = reinterpret_cast<VkDeviceMemory>(uintptr_t(3));
    const auto add = [&](VkDevice owner, VkDeviceMemory memory, uint32_t type, VkDeviceSize bytes, Kind kind)
    {
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.memoryTypeIndex = type;
        info.allocationSize = bytes;
        Tracker::allocated(owner, memory, props, info, {kind});
    };

    Tracker::attach(device);
    Tracker::attach(other);
    add(device, a, 0, 512, Kind::Image);
    add(device, b, 1, 1024, Kind::Acceleration);
    add(device, c, 2, 256, Kind::Transfer);
    add(other, a, 0, 128, Kind::Buffer);
    Snapshot view;
    Tracker::read(device, view);
    const auto& t = view.totals;
    CHECK(t.live.count == 3 && t.live.bytes == 1792 && t.local.bytes == 1536);
    CHECK(t.groups[size_t(Kind::Acceleration)].bytes == 1024 && !t.groups[size_t(Kind::Buffer)].count);
    CHECK(t.heaps[0].count == 2 && t.heaps[1].bytes == 256);
    CHECK(view.allocations.size() == 3 && view.allocations.front().bytes == 1024);

    // Extending a resident heap must refresh existing snapshots without changing its ID or bytes.
    const auto image = reinterpret_cast<VkImage>(uintptr_t(12));
    const auto id = view.allocations[1].id;
    Tracker::imageBound(device, a, {image, 64, 128});
    Tracker::read(device, view);
    CHECK(t.created == 3 && !t.released && t.live.bytes == 1792 && t.bindingChanges == 1);
    CHECK(view.allocations[1].id == id && view.allocations[1].resource.images.size() == 1);
    const auto& binding = view.allocations[1].resource.images[0];
    CHECK(binding.image == image && binding.offset == 64 && binding.bytes == 128);

    // Replacing an image at the same address leaves net usage unchanged.
    const auto mark = t.created;
    Tracker::released(device, a);
    add(device, a, 0, 512, Kind::Depth);
    Tracker::released(device, c);
    Tracker::released(device, c);
    add(device, c, 2, 256, Kind::Transfer);
    Tracker::read(device, view);
    CHECK(t.live.bytes == 1792 && t.released == 2 && t.created == 5);
    CHECK(!t.groups[size_t(Kind::Image)].count && t.groups[size_t(Kind::Depth)].bytes == 512);
    CHECK(view.retainedSince(mark).count == 2 && view.retainedSince(mark).bytes == 768);

    for (auto handle : {a, b, c})
        Tracker::released(device, handle);
    Tracker::read(device, view);
    CHECK(view.allocations.empty() && !view.retainedSince(mark).count);
    CHECK(!t.live.bytes && !t.local.count && t.peak == 1792 && t.localPeak == 1536);
    CHECK(Tracker::detach(device).released == 5);
    CHECK(Tracker::detach(other).live.bytes == 128);
    return 0;
}
