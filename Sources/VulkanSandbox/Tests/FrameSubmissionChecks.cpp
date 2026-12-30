#include "Render/Vulkan/FrameSubmission.h"

#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Vulkan/Swapchain.h"
#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<FrameSubmission>);
static_assert(std::is_trivially_copyable_v<FrameContext>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Frame check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    uint32_t live(VkDevice device)
    {
        Memory::Snapshot snapshot;
        Memory::Tracker::read(device, snapshot);
        return snapshot.totals.live.count;
    }

    bool exercise(const VulkanDeviceInfo& vk, const Swapchain& swapchain, uint32_t count,
                  FrameSubmission& submission, Buffer& target)
    {
        DebugUtils debug;
        CHECK(!submission.initialize(vk, 0, debug));
        CHECK(submission.initialize(vk, count, debug));
        CHECK(!submission.initialize(vk, count, debug));
        CHECK(!submission.waitForSlot(0));
        CHECK(submission.attach(swapchain, debug));
        CHECK(!submission.attach(swapchain, debug));
        CHECK(!submission.waitForSlot(count));
        CHECK(!submission.acquire() && !submission.begin() && !submission.end());
        CHECK(!submission.submit() && !submission.present());

        const uint32_t first = 41, next = 82, last = 123;
        CHECK(submission.queueGeometry(target, &first));
        CHECK(live(vk.device) == 2);
        VkCommandBuffer commands[2]{};
        for (uint32_t i = 0; i < count * 3 + 2; ++i)
        {
            const auto slot = i % count;
            CHECK(submission.waitForSlot(slot));
            CHECK(!submission.waitForSlot(slot));
            if (i == count)
                CHECK(submission.uploadStats().cachedBytes == StagingPool::small);
            if (i == count + 1)
            {
                CHECK(submission.uploadStats().cachedBytes == 2 * StagingPool::small);
                CHECK(submission.queueGeometry(target, &last));
                CHECK(submission.uploadStats().reused == 1 && live(vk.device) == 3);
            }

            auto acquired = submission.acquire();
            CHECK(acquired && *acquired != PresentationStatus::OutOfDate);
            CHECK(!submission.acquire());
            auto frame = submission.begin();
            CHECK(frame && frame->commands && frame->slot == slot && frame->imageIndex < swapchain.ImageCount());
            CHECK(!submission.begin() && !submission.submit());
            if (commands[slot])
                CHECK(commands[slot] == frame->commands);
            commands[slot] = frame->commands;
            if (count == 2 && i)
                CHECK(commands[0] != commands[1]);

            // Shader replacement can wait for prior work while the current slot is recording.
            if (i == 1 || i == 2)
            {
                CHECK(submission.waitForFrames());
                auto data = target.mapped<uint32_t>();
                CHECK(data && data->front() == (i == 1 ? first : next));
            }

            CHECK(submission.recordUploads());
            CHECK(!submission.recordUploads());
            if (!i)
            {
                // Uploads requested after this frame's upload pass belong to the next submission.
                CHECK(submission.queueGeometry(target, &next));
                CHECK(live(vk.device) == 3);
            }

            Texture screen;
            CHECK(screen.attachSwapchainImage(swapchain.Images()[frame->imageIndex],
                                              swapchain.ImageViews()[frame->imageIndex],
                                              vk.enabled.synchronization2 ? BarrierMode::Synchronization2 : BarrierMode::Core));
            screen.transition(frame->commands, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            screen.transition(frame->commands, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            CHECK(submission.end());
            CHECK(!submission.end() && !submission.present());
            CHECK(submission.submit());
            CHECK(!submission.submit());
            auto presented = submission.present();
            CHECK(presented && *presented != PresentationStatus::OutOfDate);
            CHECK(!submission.present());

            if (i == count + 1)
            {
                CHECK(submission.waitIdle());
                submission.detach();
                CHECK(!submission.waitForSlot(0));
                CHECK(submission.attach(swapchain, debug));
            }
        }
        CHECK(submission.waitForFrames());
        auto data = target.mapped<uint32_t>();
        CHECK(data && data->front() == last);
        CHECK(submission.uploadStats().requests == 3 && submission.uploadStats().allocations == 2);
        std::printf("Frame submission | %s | %u slots | %u images | uploads verified\n",
                    vk.enabled.synchronization2 ? "submit2" : "legacy", count, swapchain.ImageCount());
        return true;
    }

    bool run(const Eugenix::Window& window, bool sync2)
    {
        VulkanDeviceContext context;
        VulkanConfig request;
        request.apiVersion = sync2 ? VK_API_VERSION_1_3 : VK_API_VERSION_1_0;
        request.synchronization2 = sync2;
        CHECK(context.initialize(window, request, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        Swapchain swapchain;
        const auto created = swapchain.replace(vk, {window.GetWidth(), window.GetHeight()});
        bool success = created.has_value();
        Memory::Tracker::attach(vk.device);
        if (success)
        {
            Buffer target;
            FrameSubmission submission;
            success = target.init(vk, sizeof(uint32_t), VK_BUFFER_USAGE_TRANSFER_DST_BIT).has_value();
            for (uint32_t count : {1u, 2u})
            {
                if (success)
                    success = exercise(vk, swapchain, count, submission, target);
                if (submission.initialized() && !submission.waitIdle())
                    success = false;
                submission.shutdown();
                submission.shutdown();
                if (submission.initialized() || live(vk.device) != 1)
                    success = false;
            }
        }
        const auto totals = Memory::Tracker::detach(vk.device);
        swapchain.reset();
        CHECK(success && totals.created == totals.released && !totals.live.count);
        return true;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Frame submission", 320, 240, true}))
        return 1;
    const bool success = run(window, false) && run(window, true);
    window.Shutdown();
    return success ? 0 : 1;
}
