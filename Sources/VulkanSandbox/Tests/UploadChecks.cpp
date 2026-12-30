#include "Render/Vulkan/UploadBatch.h"

#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Vulkan/FrameSubmission.h"
#include "Render/Vulkan/Swapchain.h"

#include <algorithm>
#include <cstdio>
#include <numeric>

using namespace Eugenix::Vulkan;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Upload check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    bool checkPool(const VulkanDeviceInfo& vk)
    {
        StagingPool pool;
        UploadBatch batch;
        Buffer target, large;
        std::vector<uint8_t> data(StagingPool::large + 16, 7);
        CHECK(target.init(vk, StagingPool::large, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
        CHECK(large.init(vk, data.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT));
        CHECK(!batch.add(vk, pool, target, nullptr));
        for (size_t i = 0; i < StagingPool::perSize + 1; ++i)
            CHECK(batch.add(vk, pool, target, data.data()));
        CHECK(batch.add(vk, pool, large, data.data()));
        CHECK(!pool.stats().cachedBytes && !pool.stats().reused);
        batch.retire(pool); // Never submitted.
        CHECK(pool.stats().cachedBytes == StagingPool::perSize * StagingPool::large);
        CHECK(batch.add(vk, pool, target, data.data()));
        CHECK(pool.stats().reused == 1 && pool.stats().allocations == StagingPool::perSize + 2);
        batch.clear();
        pool.reset();
        CHECK(!pool.stats().cachedBytes && !pool.stats().requests);
        return true;
    }

    void readImage(VkCommandBuffer cmd, Texture& image, Buffer& output, size_t offset, uint32_t mip = 0)
    {
        if (image.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            image.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.bufferOffset = offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, image.layers};
        copy.imageExtent = {image.extent.width >> mip, image.extent.height >> mip, image.slices()};
        vkCmdCopyImageToBuffer(cmd, image.handle(), image.layout, output.handle(), 1, &copy);
    }

    struct Fixture
    {
        Buffer geometry, output;
        Texture small, cube, preview, compressed;

        bool run(const VulkanDeviceInfo& vk, const Swapchain& chain, FrameSubmission& frames)
        {
            constexpr auto rgba = VK_FORMAT_R8G8B8A8_UNORM;
            const bool bc = vk.enabled.features.textureCompressionBC;
            CHECK(geometry.init(vk, 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            CHECK(output.init(vk, 160, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            CHECK(small.init(vk, {3, 1}, VK_FORMAT_R8_UNORM));
            CHECK(cube.init(vk, {1, 1}, rgba, 6));
            CHECK(preview.init(vk, {1, 1}, rgba, 1, VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core));
            if (bc)
                CHECK(compressed.init(vk, {8, 8}, VK_FORMAT_BC5_UNORM_BLOCK, 1, VK_SAMPLE_COUNT_1_BIT, 2));

            std::array<uint8_t, 80> bytes;
            std::iota(bytes.begin(), bytes.end(), uint8_t(1));
            const auto original = bytes;
            CHECK(!frames.queueUpload(small, bytes.data(), 2));
            CHECK(!frames.queueUpload(small, bytes.data(), 4));
            CHECK(!frames.queueUpload(small, nullptr, 3));
            CHECK(!frames.uploadNow(preview, bytes.data(), 4));
            CHECK(!frames.uploadStats().allocations);
            CHECK(frames.queueUpload(small, bytes.data(), 3));
            CHECK(frames.queueGeometry(geometry, bytes.data() + 3));
            CHECK(frames.queueUpload(cube, bytes.data() + 11, 24));
            if (bc)
            {
                CHECK(!frames.queueUpload(compressed, bytes.data(), bytes.size() - 1));
                CHECK(frames.queueUpload(compressed, bytes.data(), bytes.size()));
            }
            bytes.fill(0); // Pending transfers must not depend on the caller's storage.

            CHECK(frames.waitForSlot(0));
            auto acquired = frames.acquire();
            CHECK(acquired && *acquired != PresentationStatus::OutOfDate);
            auto frame = frames.begin();
            CHECK(frame);
            const auto cmd = frame->commands;
            CHECK(!frames.uploadNow(preview, bytes.data(), 4));
            ResourceEvents trace;
            ResourceEvents::Scope scope(&trace, cmd);
            CHECK(frames.recordUploads());
            CHECK(frames.uploadNow(preview, original.data() + 35, 4));
            const auto& stats = frames.uploadStats();
            CHECK(stats.requests == (bc ? 5 : 4) && stats.bytes == (bc ? 119 : 39));
            CHECK(stats.allocations == 1 && !stats.cachedBytes);
            CHECK(std::ranges::any_of(trace.events, [](const auto& event) {
                return event.op == ResourceEvents::Op::CopyRead && event.offset == 16 && event.bytes == 8;
            }));

            readImage(cmd, small, output, 0);
            readImage(cmd, cube, output, 16);
            readImage(cmd, preview, output, 48);
            if (bc)
            {
                readImage(cmd, compressed, output, 64);
                readImage(cmd, compressed, output, 128, 1);
            }
            VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            ready.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                                 0, 1, &ready, 0, nullptr, 0, nullptr);
            Texture screen;
            CHECK(screen.attachSwapchainImage(chain.Images()[frame->imageIndex], chain.ImageViews()[frame->imageIndex]));
            screen.transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            CHECK(frames.end() && frames.submit());
            CHECK(frames.present() && frames.waitForFrames());
            const auto pixels = output.mapped<uint8_t>();
            const auto mesh = geometry.mapped<uint8_t>();
            CHECK(pixels && mesh && std::ranges::equal(*mesh, std::span(original).subspan(3, 8)));
            CHECK(std::ranges::equal(pixels->first(3), std::span(original).first(3)));
            CHECK(std::ranges::equal(pixels->subspan(16, 24), std::span(original).subspan(11, 24)));
            CHECK(std::ranges::equal(pixels->subspan(48, 4), std::span(original).subspan(35, 4)));
            if (bc)
                CHECK(std::ranges::equal(pixels->subspan(64, 80), original));
            std::printf("Mixed upload | %llu requests | %llu allocations | BC5 %s\n",
                        stats.requests, stats.allocations, bc ? "verified" : "unsupported");
            return true;
        }
    };

    bool check(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.apiVersion = VK_API_VERSION_1_3;
        config.synchronization2 = true;
        config.optionalTextureCompressionBC = true;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        CHECK(checkPool(vk));
        Swapchain chain;
        CHECK(chain.replace(vk, {window.GetWidth(), window.GetHeight()}));
        Fixture fixture;
        DebugUtils debug;
        FrameSubmission frames;
        CHECK(frames.initialize(vk, 1, debug) && frames.attach(chain, debug));
        const bool ok = fixture.run(vk, chain, frames);
        CHECK(frames.waitIdle() && ok);
        return true;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Staging uploads", 320, 240, true}))
        return 1;
    const bool success = check(window);
    window.Shutdown();
    return success ? 0 : 1;
}
