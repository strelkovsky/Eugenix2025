#include "Render/Vulkan/UploadBatch.h"
#include "ResourceSnapshot.h"
#include <cstring>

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

    void readImage(VkCommandBuffer cmd, Texture& image, Buffer& output, size_t offset, size_t bytes, uint32_t mip = 0)
    {
        if (image.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            image.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.bufferOffset = offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, image.layers};
        copy.imageExtent = {image.extent.width >> mip, image.extent.height >> mip, image.slices()};
        TransferEncoder(cmd).readImage(image.handle(), output.handle(), copy, bytes);
    }

    struct Fixture
    {
        Buffer geometry, output, work, staging;
        Texture small, cube, preview, compressed, target;
        ResourceSnapshot snapshot;

        bool transfers(const VulkanDeviceInfo& vk, VkCommandBuffer cmd, const ResourceEvents& trace)
        {
            using Op = ResourceEvents::Op;
            const TransferEncoder encoder(cmd);
            CHECK(work.init(vk, 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            CHECK(staging.init(vk, 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
            CHECK(target.init(vk, {2, 1}, VK_FORMAT_R8G8B8A8_UNORM));
            const uint32_t word = 0x12345678;
            const auto data = std::as_bytes(std::span(&word, 1));
            const auto count = trace.events.size();
            CHECK(!encoder.update(work, 1, data) && !encoder.update(work, 16, data));
            CHECK(!encoder.update(work, 0, data.first(3)));
            CHECK(!encoder.fill(work, 0, 0, 0) && !encoder.fill(work, 4, VK_WHOLE_SIZE, 0));
            CHECK(!encoder.copyBuffer(work, staging, {0, 0, 4})); // No requested transfer source usage.
            CHECK(!snapshot.copy(vk.device, vk.memory, cmd, work, 17));
            CHECK(!snapshot.copy(vk.device, vk.physicalDevice, vk.memory, cmd, cube, 32, 0));
            CHECK(!snapshot.copy(vk.device, vk.physicalDevice, vk.memory, cmd, cube, 0, 6));

            TransferEncoder::BufferRead reads[]{{&work, {0, 4, 8}}, {&work, {12, 8, 4}}};
            CHECK(!encoder.readBuffers(reads, staging)); // Overlapping destinations.
            reads[1].region = {14, 0, 4};
            CHECK(!encoder.readBuffers(reads, staging));
            CHECK(trace.events.size() == count);
            CHECK(encoder.fill(work, 0, 8, 0xabababab));
            CHECK(encoder.update(work, 12, data));
            CHECK(trace.events[count].op == Op::Fill && trace.events[count].bytes == 8);
            CHECK(trace.events.back().op == Op::Update && trace.events.back().offset == 12);
            reads[1].region = {12, 0, 4};
            CHECK(encoder.readBuffers(reads, staging));
            CHECK(snapshot.copy(vk.device, vk.memory, cmd, work, 12));

            target.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkImageCopy regions[2]{};
            for (uint32_t i = 0; i < 2; ++i)
            {
                regions[i].srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 2 + i * 3, 1};
                regions[i].dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                regions[i].dstOffset.x = int(i);
                regions[i].extent = {1, 1, 1};
            }
            const auto before = trace.events.size();
            regions[1].srcSubresource.baseArrayLayer = 6;
            CHECK(!encoder.copyImage(cube, target, regions));
            regions[1].srcSubresource.baseArrayLayer = 5;
            regions[1].dstOffset.x = 2;
            CHECK(!encoder.copyImage(cube, target, regions));
            CHECK(trace.events.size() == before);
            regions[1].dstOffset.x = 1;
            CHECK(encoder.copyImage(cube, target, regions));
            CHECK(trace.events[before].op == Op::CopyRead && trace.events[before].layer == 2);
            CHECK(trace.events[before + 1].op == Op::CopyWrite);
            CHECK(trace.events.back().op == Op::CopyRead && trace.events.back().layer == 5);
            readImage(cmd, target, output, 144, 8);
            CHECK(trace.events.back().buffer == output.handle() && trace.events.back().offset == 144);
            return true;
        }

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

            readImage(cmd, small, output, 0, 3);
            readImage(cmd, cube, output, 16, 24);
            readImage(cmd, preview, output, 48, 4);
            CHECK(transfers(vk, cmd, trace));
            if (bc)
            {
                readImage(cmd, compressed, output, 64, 64);
                readImage(cmd, compressed, output, 128, 16, 1);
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
            CHECK(std::ranges::equal(pixels->subspan(144, 4), std::span(original).subspan(19, 4)));
            CHECK(std::ranges::equal(pixels->subspan(148, 4), std::span(original).subspan(31, 4)));
            const auto words = staging.mapped<uint32_t>();
            CHECK(words && (*words)[0] == 0x12345678 && (*words)[1] == 0xabababab && (*words)[2] == 0xabababab);
            CHECK(snapshot.resolve() && snapshot.length == 4);
            CHECK(std::memcmp(snapshot.bytes.data(), words->data(), 4) == 0);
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
