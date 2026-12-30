#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Vulkan/DescriptorSets.h"
#include "Render/Vulkan/FrameSubmission.h"
#include "Render/Vulkan/PipelineCatalog.h"
#include "Render/Vulkan/Swapchain.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<DescriptorSets>);
static_assert(!std::is_copy_constructible_v<UniformBindings>);
static_assert(!std::is_copy_constructible_v<DrawBindings>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Descriptor check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    bool checkPools(const VulkanDeviceInfo& vk)
    {
        DescriptorSets sets;
        VkDescriptorSetLayoutBinding entries[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2, VK_SHADER_STAGE_VERTEX_BIT}};
        auto init = [&](uint32_t count) { return sets.init(vk.device, vk.allocator, entries, count, 2); };
        CHECK(!sets.allocate() && !sets.recycle(0));
        CHECK(!init(0) && !init(UINT32_MAX) && !sets.layout());
        CHECK(init(2) && !init(1) && sets.layout());
        CHECK(!sets.allocate(2) && !sets.recycle(2));
        CHECK(sets.allocate(0) && sets.allocate(0) && !sets.allocate(0));
        CHECK(sets.allocate(1) && sets.recycle(0));
        CHECK(sets.allocate(1) && !sets.allocate(1));
        CHECK(sets.allocate(0));
        sets.reset();
        sets.reset();
        CHECK(!sets.layout() && init(1));

        Pipelines::Layout description;
        UniformBindings uniforms;
        CHECK(!uniforms.init(vk, 0, 64, description));
        CHECK(uniforms.init(vk, 2, 64, description));
        CHECK(description.bindings.size() == 1 && description.bindings[0].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
        CHECK(uniforms.buffer(0).handle() != uniforms.buffer(1).handle());
        CHECK(!uniforms.init(vk, 2, 64, description));
        uniforms.reset();
        CHECK(!uniforms.layout() && uniforms.init(vk, 1, 64, description));
        CHECK(description.bindings.size() == 1);
        return true;
    }

    bool checkDraws(const VulkanDeviceInfo& vk, Swapchain& chain, FrameSubmission& frames, DrawBindings& draws,
                    Buffer& buffer)
    {
        Pipelines::Layout catalog;
        CHECK(!draws.begin(0) && !draws.init(vk, 2, 2, 3, false, catalog));
        CHECK(draws.init(vk, 2, 2, 64, true, catalog));
        CHECK(catalog.bindings.size() == 18 && catalog.bindings[13].count == 4 && catalog.push.size == 64);
        draws.reset();
        CHECK(draws.init(vk, 2, 2, 64, false, catalog));
        CHECK(catalog.bindings.size() == 15 && !draws.begin(2));

        const auto offset = uint32_t(vk.properties.limits.minUniformBufferOffsetAlignment);
        CHECK(buffer.init(vk, offset + 64, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT));
        DescriptorKey key;
        key.buffers[0] = {buffer.handle(), 0, 64};

        for (uint32_t n = 0; n < 5; ++n)
        {
            CHECK(frames.waitForSlot(n % 2));
            auto acquired = frames.acquire();
            CHECK(acquired && *acquired != PresentationStatus::OutOfDate);
            auto frame = frames.begin();
            CHECK(frame);
            auto bind = [&](uint32_t dynamic, bool cache = true, VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS)
            {
                return draws.bind(frame->commands, point, key, dynamic, cache);
            };
            if (!n)
                CHECK(!bind(0));
            CHECK(draws.begin(frame->slot));
            auto first = bind(0);
            CHECK(first && !first->hit && first->bound);
            auto repeat = bind(0);
            CHECK(repeat && repeat->hit && !repeat->bound);
            auto moved = bind(offset);
            CHECK(moved && moved->hit && moved->bound);
            if (vk.graphicsSupportsCompute())
            {
                auto compute = bind(offset, true, VK_PIPELINE_BIND_POINT_COMPUTE);
                CHECK(compute && compute->hit && compute->bound);
            }
            auto uncached = bind(0, false);
            CHECK(uncached && !uncached->hit && uncached->bound);
            CHECK(!bind(0)); // Both sets are in use. A disabled cache must not leave a stale hit.

            Texture image;
            CHECK(image.attachSwapchainImage(chain.Images()[frame->imageIndex], chain.ImageViews()[frame->imageIndex],
                                             BarrierMode::Core));
            image.transition(frame->commands, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            image.transition(frame->commands, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            CHECK(frames.end() && frames.submit());
            auto presented = frames.present();
            CHECK(presented && *presented != PresentationStatus::OutOfDate);
        }
        return true;
    }

    bool run(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        CHECK(context.initialize(window, {}, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        CHECK(checkPools(vk));
        Swapchain chain;
        CHECK(chain.replace(vk, {window.GetWidth(), window.GetHeight()}));
        Buffer buffer;
        DrawBindings draws;
        FrameSubmission frames;
        DebugUtils debug;
        CHECK(frames.initialize(vk, 2, debug) && frames.attach(chain, debug));
        const bool ok = checkDraws(vk, chain, frames, draws, buffer);
        CHECK(frames.waitIdle() && ok);
        std::puts("Descriptor sets | pool isolation, frame reuse, dynamic offsets and bind cache verified");
        return true;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Descriptor checks", 320, 240, true}))
        return 1;
    const bool success = run(window);
    window.Shutdown();
    return success ? 0 : 1;
}
