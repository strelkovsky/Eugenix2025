#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/TransientImagePool.h"
#include "Tutorials/ResourceStateTracker.h"

#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Tutorial;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Barrier encoder check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    bool record(const VulkanDeviceInfo& vk, VkCommandBuffer cmd)
    {
        using Graph = RenderGraphCompiler<int>;
        using Image = GraphImageLayouts::Barrier;
        using Op = ResourceEvents::Op;
        constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;
        constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        constexpr auto mode = BarrierMode::FragmentCompute;
        constexpr auto compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

        Buffer buffer;
        Texture a, b;
        TransientImagePool pool;
        CHECK(buffer.init(vk, 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
        CHECK(a.init(vk, {8, 8}, hdr, 1, VK_SAMPLE_COUNT_1_BIT, 3, mode));
        CHECK(b.init(vk, {8, 8}, hdr, 1, VK_SAMPLE_COUNT_1_BIT, 1, mode));
        auto pair = pool.createPair(vk.physicalDevice, vk.device, vk.memory, {8, 8}, mode);
        CHECK(pair);

        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS);
        ResourceEvents events;
        ResourceEvents::Scope scope(&events, cmd);
        ResourceStateTracker states;
        states.beginFrame(mode, true);
        BarrierEncoder(cmd).buffers({});
        BarrierEncoder(cmd).images({});
        CHECK(!events.barriers.calls);

        Graph::Step step{};
        const Graph::BufferScope write{compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        const Graph::BufferScope read{compute, VK_ACCESS_2_SHADER_STORAGE_READ_BIT};
        const std::array<Buffer*, 2> slots{&buffer, nullptr};
        step.pass.buffers = {{0, 0, read, {0, 256}}};
        step.bufferBefore = {{0, write, read, {0, 32}}, {2, write, read, {128, VK_WHOLE_SIZE}}};
        CHECK(!states.graphBuffers(cmd, step, slots));
        step.bufferBefore.back().slot = 1;
        CHECK(!states.graphBuffers(cmd, step, slots));
        step.bufferBefore.back().slot = 0;
        step.bufferBefore.back().range.bytes = 129;
        CHECK(!states.graphBuffers(cmd, step, slots));
        CHECK(events.events.empty());
        step.bufferBefore.back().range.bytes = VK_WHOLE_SIZE;
        CHECK(states.graphBuffers(cmd, step, slots));
        CHECK(events.barriers.calls == 1 && events.barriers.saved == 1 && events.events.size() == 2);
        CHECK(events.events[0].op == Op::BufferBarrier && events.events[0].bytes == 32);
        CHECK(events.events[1].offset == 128 && events.events[1].bytes == VK_WHOLE_SIZE);
        states.beginFrame(mode, false);
        CHECK(states.graphBuffers(cmd, step, slots));
        CHECK(events.barriers.calls == 3);

        states.beginFrame(mode, true);
        const auto resolve = [&](size_t i) { return i == 0 ? &a : i == 1 ? &b : nullptr; };
        Image images[]{{0, general}, {2, sampled}};
        images[0].previous = sampled;
        CHECK(!states.graphImages(cmd, images, resolve));
        images[1] = {1, sampled, true};
        CHECK(!states.graphImages(cmd, images, resolve));
        images[1] = {0, general, true, 2};
        CHECK(!states.graphImages(cmd, images, resolve));
        CHECK(a.layout == VK_IMAGE_LAYOUT_UNDEFINED && images[0].previous == sampled && events.barriers.calls == 3);

        images[1] = {1, general};
        CHECK(states.graphImages(cmd, images, resolve));
        CHECK(events.barriers.calls == 4 && events.barriers.saved == 2 && a.layout == general && b.layout == general);
        CHECK(images[0].previous == VK_IMAGE_LAYOUT_UNDEFINED);
        Image ordered[]{{0, general, true}, {0, general, true, 1}, {0, sampled, true}, {0, sampled, true}};
        CHECK(states.graphImages(cmd, ordered, resolve));
        CHECK(events.barriers.calls == 7 && ordered[3].previous == sampled && a.layout == sampled);
        const auto& mip = events.events[events.events.size() - 2];
        CHECK(mip.from == general && mip.to == general && mip.mip == 1 && mip.levels == 1);
        CHECK(mip.srcAccess == VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT && mip.dstAccess == VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

        states.beforeCompute(cmd);
        states.beforeCompute(cmd);
        states.afterCompute(cmd, {.sync = ComputeSync::BufferGraph});
        states.afterCompute(cmd, {.output = &a, .sync = ComputeSync::ImageTransition});
        CHECK(events.barriers.calls == 8);
        states.afterCompute(cmd, {.sync = ComputeSync::IndirectInstances});
        CHECK(events.events.back().dstAccess & VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
        states.beginFrame(BarrierMode::Synchronization2, false);
        states.beforeCompute(cmd);
        states.afterCompute(cmd, {.sync = ComputeSync::BufferGraph});
        CHECK(events.barriers.calls == 11 && events.events.back().dstStage == allStages);

        // Dedicated-only images cannot alias on some devices.
        if (*pair)
        {
            auto shared = [&](size_t i) { return &(*pair)->image(i); };
            shared(0)->transition(cmd, general);
            Image switchOwner[]{{1, general}, {0, sampled, true}};
            CHECK(!states.graphImages(cmd, switchOwner, shared));
            CHECK(shared(0)->layout == general && shared(1)->layout == VK_IMAGE_LAYOUT_UNDEFINED);
            CHECK(states.graphImages(cmd, {switchOwner, 1}, shared));
            CHECK(shared(0)->layout == VK_IMAGE_LAYOUT_UNDEFINED && shared(1)->layout == general);
            CHECK(events.events.back().batchSize == 2 && events.events[events.events.size() - 2].op == Op::Global);
        }
        CHECK(vkEndCommandBuffer(cmd) == VK_SUCCESS);
        return true;
    }

    bool run(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.apiVersion = VK_API_VERSION_1_3;
        config.synchronization2 = true;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        info.queueFamilyIndex = vk.graphicsFamily;
        VkCommandPool pool{};
        CHECK(vkCreateCommandPool(vk.device, &info, nullptr, &pool) == VK_SUCCESS);
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = pool;
        alloc.commandBufferCount = 1;
        VkCommandBuffer cmd{};
        const bool ok = vkAllocateCommandBuffers(vk.device, &alloc, &cmd) == VK_SUCCESS && record(vk, cmd);
        vkDestroyCommandPool(vk.device, pool, nullptr);
        return ok;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Barrier encoder checks", 320, 240, true}))
        return 1;
    const bool success = run(window);
    window.Shutdown();
    return success ? 0 : 1;
}
