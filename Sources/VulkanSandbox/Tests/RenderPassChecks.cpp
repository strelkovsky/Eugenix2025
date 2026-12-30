#include "Render/Vulkan/RenderPassScope.h"

#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Vulkan/FrameSubmission.h"
#include "Render/Vulkan/Swapchain.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<SwapchainPass>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Render pass check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    struct Recorder
    {
        VkCommandBuffer cmd;
        VkClearColorValue background{};
        unsigned ends{};

        Status beginTargets(const RenderTargets& targets, std::span<Texture* const> inputs, bool prepared)
        {
            const auto mode = prepared ? AttachmentTransitions::Prepared : AttachmentTransitions::Immediate;
            EX_TRY(beginRendering(cmd, targets, mode, inputs));
            return {};
        }

        void end()
        {
            ++ends;
            endRendering(cmd);
        }
    };

    static_assert(!std::is_copy_constructible_v<RenderPassScope<Recorder>>);
    static_assert(!std::is_move_constructible_v<RenderPassScope<Recorder>>);

    bool scopedRecording(VkCommandBuffer cmd, Texture& color)
    {
        Recorder recorder{cmd};
        {
            RenderPassScope rejected(recorder);
            CHECK(!rejected.begin({}));
        }
        CHECK(recorder.ends == 0);

        const auto draw = []() -> Status { return fail(ErrorKind::Asset, "Draw failed"); };
        const auto record = [&]() -> Status
        {
            RenderPassScope scope(recorder);
            EX_TRY(scope.begin({&color}, nullptr, true));
            EX_TRY(draw());
            return {};
        };
        auto result = record();
        CHECK(!result && result.error().kind == ErrorKind::Asset && result.error().message == "Draw failed");
        CHECK(recorder.ends == 1);

        // Continue in the same command buffer. The red clear must survive both loads.
        {
            RenderPassScope scope(recorder);
            CHECK(scope.begin({&color}, nullptr, true));
            CHECK(!scope.begin({&color}));
            CHECK(recorder.ends == 1);
            scope.finish();
            scope.finish();
            CHECK(recorder.ends == 2);
            CHECK(scope.begin({&color}, nullptr, true));
        }
        CHECK(recorder.ends == 3);
        return true;
    }

    struct Offscreen
    {
        Texture a, b, depth, cube, multisample;
        Buffer pixel;

        bool record(const VulkanDeviceInfo& vk, VkCommandBuffer cmd)
        {
            constexpr VkExtent2D size{32, 32};
            constexpr auto rgba = VK_FORMAT_R8G8B8A8_UNORM;
            constexpr auto mode = BarrierMode::FragmentCompute;
            CHECK(a.init(vk, size, rgba, 1, VK_SAMPLE_COUNT_1_BIT, 1, mode));
            CHECK(b.init(vk, size, hdr, 1, VK_SAMPLE_COUNT_1_BIT, 1, mode));
            CHECK(depth.init(vk, size, depthFormat, 1, VK_SAMPLE_COUNT_1_BIT, 1, mode));
            CHECK(cube.init(vk, size, rgba, 6));

            ResourceEvents trace;
            ResourceEvents::Scope scope(&trace, cmd);
            const std::array colors{&a, &b};
            RenderTargets mrt{colors, &depth};
            CHECK(!beginRendering(cmd, {}));
            CHECK(!beginRendering(cmd, {.colors = std::array{&a}, .resolve = &b}));
            CHECK(!beginRendering(cmd, {.colors = std::array{&cube}, .face = 6}));
            CHECK(!beginRendering(cmd, {.colors = std::array{&depth}}));
            CHECK(!beginRendering(cmd, mrt, AttachmentTransitions::Prepared));
            CHECK(trace.events.empty() && a.layout == VK_IMAGE_LAYOUT_UNDEFINED);

            auto formats = beginRendering(cmd, mrt, AttachmentTransitions::Batched);
            CHECK(trace.barriers.calls == 1 && trace.barriers.largest == 3);
            CHECK(formats && formats->formats[0] == rgba && formats->formats[1] == hdr &&
                  !formats->formats[2] && formats->depth == depthFormat);
            endRendering(cmd);

            // The graph supplies the dependency before a prepared load.
            a.transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            b.transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            const auto before = trace.events.size();
            mrt.load = true;
            CHECK(beginRendering(cmd, mrt, AttachmentTransitions::Prepared));
            endRendering(cmd);
            CHECK(trace.events.size() == before + 3);
            for (size_t i = before; i < trace.events.size(); ++i)
                CHECK(trace.events[i].op == ResourceEvents::Op::Load);

            CHECK(beginRendering(cmd, {.depth = &depth, .preserveDepth = true}));
            endRendering(cmd);
            CHECK(trace.events.back().depth && trace.events.back().op == ResourceEvents::Op::Load);
            CHECK(beginRendering(cmd, {.colors = std::array{&cube}, .face = 4, .singleFace = true}));
            endRendering(cmd);
            CHECK(trace.events.back().layer == 4 && trace.events.back().layers == 1);

            ResourceEvents::inPass(2);
            const VkClearColorValue red{{1, 0, 0, 1}};
            if (vk.properties.limits.framebufferColorSampleCounts & VK_SAMPLE_COUNT_4_BIT)
            {
                CHECK(multisample.init(vk, size, rgba, 1, VK_SAMPLE_COUNT_4_BIT));
                CHECK(!beginRendering(cmd, {.colors = std::array{&multisample}, .depth = &depth}));
                formats = beginRendering(cmd, {.colors = std::array{&multisample}, .resolve = &a, .clear = red});
                CHECK(formats && formats->samples == VK_SAMPLE_COUNT_4_BIT);
                endRendering(cmd);
                CHECK(trace.events.back().op == ResourceEvents::Op::Resolve && trace.events.back().image == a.handle());
            }
            else
            {
                CHECK(beginRendering(cmd, {.colors = std::array{&a}, .clear = red}));
                endRendering(cmd);
            }

            // Load must preserve the previous clear (or its resolve) despite a different clear value.
            ResourceEvents::inPass(3);
            CHECK(scopedRecording(cmd, a));
            CHECK(pixel.init(vk, 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            a.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {1, 1, 1};
            TransferEncoder(cmd).readImage(a.handle(), pixel.handle(), copy, pixel.size());
            VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            ready.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                                 0, 1, &ready, 0, nullptr, 0, nullptr);
            return true;
        }
    };

    bool frame(const VulkanDeviceInfo& vk, const Swapchain& chain, FrameSubmission& submission,
               SwapchainPass& target, Offscreen* offscreen)
    {
        CHECK(target.attach(vk, chain) && !target.attach(vk, chain));
        CHECK(bool(target.renderPass()) != bool(vk.enabled.enableDynamicRendering));
        CHECK(submission.waitForSlot(0));
        auto acquired = submission.acquire();
        CHECK(acquired && *acquired != PresentationStatus::OutOfDate);
        auto current = submission.begin();
        CHECK(current && submission.recordUploads());
        auto cmd = current->commands;
        if (offscreen)
            CHECK(offscreen->record(vk, cmd));
        CHECK(!target.begin(cmd, chain.ImageCount(), {}));
        CHECK(target.begin(cmd, current->imageIndex, {{.1f, .2f, .3f, 1}}));
        CHECK(!target.begin(cmd, current->imageIndex, {}));
        CHECK(target.end() && !target.end());
        CHECK(submission.end() && submission.submit());
        auto presented = submission.present();
        CHECK(presented && *presented != PresentationStatus::OutOfDate);
        return true;
    }

    bool run(const Eugenix::Window& window, bool dynamic)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.apiVersion = dynamic ? VK_API_VERSION_1_3 : VK_API_VERSION_1_0;
        config.enableDynamicRendering = dynamic;
        config.synchronization2 = dynamic;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        Swapchain chain;
        SwapchainPass target;
        Offscreen offscreen;
        DebugUtils debug;
        FrameSubmission submission;
        CHECK(!target.attach(vk, chain) && !target.end());
        CHECK(submission.initialize(vk, 1, debug));
        for (int i = 0; i < 2; ++i)
        {
            auto previous = target.renderPass();
            CHECK(chain.replace(vk, {window.GetWidth(), window.GetHeight()}));
            CHECK(submission.attach(chain, debug));
            bool ok = frame(vk, chain, submission, target, dynamic && !i ? &offscreen : nullptr);
            CHECK(submission.waitIdle() && ok);
            if (dynamic && !i)
            {
                auto rgba = offscreen.pixel.mapped<uint8_t>();
                CHECK(rgba && (*rgba)[0] == 255 && !(*rgba)[1] && !(*rgba)[2] && (*rgba)[3] == 255);
            }
            if (i)
                CHECK(target.renderPass() == previous);
            target.detach();
            submission.detach();
        }
        target.reset();
        target.reset();
        CHECK(!target.renderPass());
        return true;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Render passes", 320, 240, true}))
        return 1;
    const bool success = run(window, false) && run(window, true);
    window.Shutdown();
    return success ? 0 : 1;
}
