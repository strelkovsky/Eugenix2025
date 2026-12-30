#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/TransientBufferPool.h"
#include "Render/Vulkan/TransientImagePool.h"
#include "Render/Vulkan/UploadBatch.h"
#include "App/Window.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<DeviceAllocation>);
static_assert(!std::is_copy_constructible_v<Buffer>);
static_assert(!std::is_copy_constructible_v<Image>);
static_assert(!std::is_copy_constructible_v<Texture>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Resource check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

static Memory::Totals totals(VkDevice device)
{
    Memory::Snapshot snapshot;
    Memory::Tracker::read(device, snapshot);
    return snapshot.totals;
}

static bool checkBuffers(const VulkanDeviceInfo& vk)
{
    constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const uint32_t values[]{1, 2, 3, 4};
    Buffer host, local;
    // Force allocation failure after successful vkCreateBuffer, then retry on the same wrapper.
    CHECK(!host.init(vk.device, {}, sizeof(values), usage));
    CHECK(!host.handle() && !host.allocationBytes() && !host.size());
    CHECK(host.init(vk, sizeof(values), usage, values));
    CHECK(!host.init(vk, 8, usage));
    CHECK(host.bindingBytes() >= sizeof(values) && host.allocationBytes() == host.bindingBytes());
    CHECK(host.address() == 0);
    CHECK(!host.write(values, 2, sizeof(values) - 1));
    CHECK((!host.mapped<std::array<uint32_t, 3>>()));
    CHECK(local.init(vk, 32, usage, nullptr, BufferMemory::DeviceLocal));
    CHECK(!local.mapped<uint32_t>());
    CHECK(!host.copyTo(VK_NULL_HANDLE, local)); // No transfer destination usage.
    const auto handle = host.handle();
    host.swap(local);
    CHECK(!host.mapped<uint32_t>() && local.handle() == handle);
    const auto mapped = local.mapped<uint32_t>();
    CHECK(mapped && mapped->size() == 4 && (*mapped)[2] == 3);
    CHECK(totals(vk.device).live.count == 2);

    UploadBatch uploads;
    StagingPool pool;
    CHECK(!uploads.add(vk, pool, local, values));
    CHECK(uploads.record(VK_NULL_HANDLE)); // A rejected upload left no staging item.
    return true;
}

static bool checkImages(const VulkanDeviceInfo& vk)
{
    Texture cube, volume;
    CHECK(!cube.init(vk.device, {}, {16, 16}, VK_FORMAT_D32_SFLOAT));
    CHECK(cube.format == VK_FORMAT_UNDEFINED && !cube.extent.width);
    CHECK(cube.viewDescription().subresourceRange.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT);
    CHECK(!cube.handle() && !cube.view() && !cube.allocationBytes());
    CHECK(!cube.init(vk, {16, 8}, hdr, 6));
    CHECK(!cube.init(vk, {16, 16}, hdr, 1, VK_SAMPLE_COUNT_1_BIT, 6));
    CHECK(cube.init(vk, {16, 16}, hdr, 6, VK_SAMPLE_COUNT_1_BIT, 3));
    CHECK(cube.view() && cube.view(0) && cube.view(2) && !cube.view(3));
    CHECK(cube.faceView(0) && cube.faceView(5) && !cube.faceView(6));
    CHECK(cube.view(0) != cube.view(2) && cube.faceView(0) != cube.faceView(5));
    const auto mip = cube.descriptor(VK_NULL_HANDLE, 2);
    CHECK(mip && mip->imageView == cube.view(2) && !cube.descriptor(VK_NULL_HANDLE, 3));
    CHECK(cube.viewDescription(2).subresourceRange.baseMipLevel == 2);
    CHECK(cube.allocationBytes() == cube.bindingBytes() && cube.bindingBytes());
    CHECK(volume.initVolume(vk, {8, 8, 4}));
    CHECK(volume.slices() == 4 && volume.viewDescription().viewType == VK_IMAGE_VIEW_TYPE_3D);
    CHECK(!volume.attachSwapchainImage(cube.handle(), cube.view()));
    {
        Texture borrowed;
        CHECK(borrowed.attachSwapchainImage(cube.handle(), cube.view()));
        CHECK(borrowed.attachSwapchainImage(volume.handle(), volume.view()));
        CHECK(!borrowed.allocationBytes() && !borrowed.bindingBytes());
        CHECK(!borrowed.init(vk, {8, 8}, hdr));
        borrowed.detachSwapchainImage();
        CHECK(!borrowed.handle() && !borrowed.view() && !borrowed.descriptor(VK_NULL_HANDLE));
        CHECK(borrowed.attachSwapchainImage(cube.handle(), cube.view()));
        volume.detachSwapchainImage();
        CHECK(volume.handle() && volume.view());
    }
    CHECK(totals(vk.device).live.count == 2);
    return true;
}

static bool checkPools(const VulkanDeviceInfo& vk)
{
    TransientBufferPool buffers;
    constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    std::vector<GraphTransientBuffer> requests{
        {0, 256, usage, {{{0, 256}, 0, 1}}},
        {1, 256, usage, {{{0, 256}, 2, 3}}}};
    auto ignore = [](VkDeviceSize) {};
    CHECK(!buffers.rebuild(vk.device, {}, requests, true, ignore));
    CHECK(!buffers.find(0) && !buffers.allocations());
    CHECK(buffers.rebuild(vk.device, vk.memory, requests, true, ignore));
    CHECK(buffers.find(0) && buffers.find(1) && buffers.find(0)->bindingBytes() >= 256);
    CHECK(buffers.allocations() == totals(vk.device).live.count);
    if (buffers.allocations() == 1)
    {
        CHECK(!buffers.find(0)->allocationBytes() && !buffers.find(1)->allocationBytes());
        CHECK(buffers.layout().offsets[0] == buffers.layout().offsets[1]);
    }
    buffers.clear();
    CHECK(!totals(vk.device).live.count);

    TransientImagePool images;
    const GraphTransientSlot pair{0, {32, 32}, hdr, 1};
    Texture* bindings[2]{};
    auto result = images.realize(vk.physicalDevice, vk.device, vk.memory, BarrierMode::Synchronization2,
                                 std::span(&pair, 1), bindings, true);
    CHECK(result && result->images == 2 && result->allocations == totals(vk.device).live.count);
    CHECK(bindings[0] && bindings[1] && bindings[0]->handle() != bindings[1]->handle());
    CHECK(bindings[0]->allocationBytes() && bindings[1]->bindingBytes());
    CHECK(bool(bindings[1]->allocationBytes()) == (result->allocations == 2));
    images.clear();
    CHECK(!totals(vk.device).live.count);

    // Reject a duplicate slot after preparing the first image. No dangling binding may escape.
    std::vector<GraphImageLayouts::Allocation> blocks(2);
    for (auto& block : blocks)
        block.images.push_back({0, {32, 32}, hdr});
    auto bind = [&]
    {
        return images.bindScratch(vk.physicalDevice, vk.device, vk.memory, BarrierMode::FragmentCompute,
                                  blocks, bindings, true, false, UINT64_MAX);
    };
    CHECK(!bind() && !bindings[0] && !bindings[1]);
    blocks[1].images.front().slot = 1;
    CHECK(bind() && bindings[0] && bindings[1]);
    const auto live = totals(vk.device).live.count;
    CHECK(live && !bindings[0]->allocationBytes() && bindings[0]->bindingBytes());
    blocks[1].images.front().slot = 0;
    CHECK(!bind() && totals(vk.device).live.count == live);
    images.clear();
    CHECK(!totals(vk.device).live.count);
    return true;
}

static bool run(const Eugenix::Window& window)
{
    VulkanDeviceContext context;
    VulkanConfig request;
    request.apiVersion = VK_API_VERSION_1_1;
    CHECK(context.initialize(window, request, DeviceDiagnostics::Off));
    const auto& vk = context.info();
    Memory::Tracker::attach(vk.device);
    const bool success = checkBuffers(vk) && checkImages(vk) && checkPools(vk);
    const auto stats = Memory::Tracker::detach(vk.device);
    std::printf("Resource lifetime | %llu created | %llu released | %u live\n",
                stats.created, stats.released, stats.live.count);
    CHECK(success && stats.created && stats.created == stats.released && !stats.live.bytes);
    return true;
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Vulkan resources", 320, 240, true}))
        return 1;
    const bool passed = run(window);
    window.Shutdown();
    return passed ? 0 : 1;
}
