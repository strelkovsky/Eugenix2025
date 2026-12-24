#pragma once

#include <array>
#include <chrono>
#include <format>
#include <optional>
#include "Writer.h"
#include "Render/Vulkan/Buffer.h"
#include "Render/Vulkan/Environment.h"
#include "Render/Vulkan/Swapchain.h"

namespace Eugenix::Vulkan::Capture
{
    class FrameCapture
    {
        using Clock = std::chrono::steady_clock;

        struct Slot
        {
            std::optional<Buffer> buffer;
            Job job;
        };

      public:
        void configure(const Options& options, std::string_view key)
        {
            _options = options;
            _key = key;
            if (_options.directory.empty())
                _options.directory = std::filesystem::path(environmentVariable(L"USERPROFILE")) /
                                     "Videos" / "Eugenix" / "VulkanSandbox";
        }

        const std::filesystem::path& directory() const { return _options.directory; }
        int64_t frame() const { return _frame; }
        bool offline() const { return !_options.video.empty(); }
        bool recording() const { return !_live.empty() || (offline() && _frame >= _options.startFrame); }

        bool automated() const { return offline() || !_options.screenshot.empty(); }

        void cancel()
        {
            // Submitted copies may still reference the buffers. Keep them until their fences signal.
            _pending.clear();
            for (auto& slot : _slots)
                slot.job = {};
            _live.clear();
            _shot.clear();
            (void)_writer.finish();
        }

        void requestScreenshot() { _shot = filename("png"); }

        void toggleVideo()
        {
            if (offline())
                return;
            if (_live.empty())
            {
                _live = filename("mp4");
                _part = 0;
            }
            else
                _live.clear();
        }

        // Called after waiting for this slot's fence, before the next acquire.
        Result<> complete(unsigned index)
        {
            if (!_pending.empty() && _pending.front() == index)
            {
                _pending.pop_front();
                auto& slot = _slots[index];
                std::span<uint8_t> pixels;
                EX_ASSIGN(pixels, slot.buffer->mapped<uint8_t>());
                slot.job.pixels.assign(pixels.begin(), pixels.end());
                EX_TRY(_writer.push(std::exchange(slot.job, Job{})));
            }
            if (_pending.empty() && !recording())
                return _writer.finish();
            return {};
        }

        Result<> record(VkCommandBuffer cmd, unsigned index, const Swapchain& swapchain, unsigned image,
                        VkDevice device, const VkPhysicalDeviceMemoryProperties& memory)
        {
            if (_frame == _options.shotFrame && !_options.screenshot.empty())
                _shot = _options.screenshot;

            if (_shot.empty() && !recording())
                return {};

            auto& slot = _slots[index];
            auto& job = slot.job;
            job.screenshot = std::exchange(_shot, {});
            const auto extent = swapchain.Extent();
            if (recording())
                scheduleVideo(job, extent);
            if (job.screenshot.empty() && job.video.empty())
                return {};

            const auto format = swapchain.ImageFormat();
            job.rgba = format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB;
            if (!swapchain.CanCapture() || (!job.rgba && format != VK_FORMAT_B8G8R8A8_UNORM &&
                                            format != VK_FORMAT_B8G8R8A8_SRGB))
                return fail(ErrorKind::Unsupported, "Capture needs a transfer-readable RGBA8 or BGRA8 swapchain");

            job.width = extent.width;
            job.height = extent.height;
            const size_t bytes = size_t(job.width) * job.height * 4;
            if (!slot.buffer || slot.buffer->size() != bytes)
            {
                Buffer buffer;
                EX_TRY(buffer.init(device, memory, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
                slot.buffer.emplace().swap(buffer);
            }

            // Both the legacy render passes and dynamic rendering leave the image ready for presentation.
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = swapchain.Images()[image];
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 0, nullptr, 0, nullptr, 1, &barrier);

            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {job.width, job.height, 1};
            vkCmdCopyImageToBuffer(cmd, barrier.image, barrier.newLayout, slot.buffer->handle(), 1, &copy);

            std::swap(barrier.oldLayout, barrier.newLayout);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barrier.dstAccessMask = 0;
            VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                 0, 1, &host, 0, nullptr, 1, &barrier);
            return {};
        }

        void submitted(unsigned index)
        {
            const auto& job = _slots[index].job;
            if (!job.screenshot.empty() || !job.video.empty())
                _pending.push_back(index);
            ++_frame;
        }

        Result<> finish(bool idle)
        {
            // Flush in submission order, even when the last frame used slot zero.
            Result<> result;
            while (idle && result && !_pending.empty())
                result = complete(_pending.front());
            for (auto& slot : _slots)
                slot.buffer.reset();
            auto closed = _writer.finish();
            if (!result)
                return result;
            if (!closed)
                return closed;
            if (idle && ((!_options.screenshot.empty() && _frame <= _options.shotFrame) ||
                         (offline() && _frame <= _options.startFrame)))
                return fail(ErrorKind::InvalidState, "Sample closed before the requested capture frame");
            return {};
        }

      private:
        std::filesystem::path filename(const char* extension) const
        {
            const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
            return _options.directory / std::format("{}-{:%Y%m%d-%H%M%S}-{}.{}", _key, now, _frame, extension);
        }

        void scheduleVideo(Job& job, VkExtent2D extent)
        {
            const auto& file = offline() ? _options.video : _live;
            const auto now = Clock::now();
            if (!_part || _extent.width != extent.width || _extent.height != extent.height)
            {
                // A sink has a fixed resolution. Start a new file without dropping the pending old frames.
                _path = file;
                if (++_part > 1)
                    _path.replace_filename(file.stem().wstring() + std::format(L"-part{}.mp4", _part));
                _extent = extent;
                _start = now;
                _next = 0;
            }

            // Offline capture keeps every submitted frame. Interactive capture keeps wall-clock time.
            const auto tick = offline() ? _next : uint64_t(std::chrono::duration<double>(now - _start).count() *
                                                           _options.fps);
            if (tick < _next)
                return;
            job.video = _path;
            job.fps = _options.fps;
            job.index = tick;
            _next = tick + 1;
        }

        Options _options;
        std::string _key;
        std::filesystem::path _shot, _live, _path;
        Clock::time_point _start;
        VkExtent2D _extent{};
        unsigned _part{};
        int64_t _frame{};
        uint64_t _next{};
        std::array<Slot, Swapchain::MAX_FRAMES_IN_FLIGHT> _slots;
        std::deque<unsigned> _pending;
        Writer _writer;
    };
} // namespace Eugenix::Vulkan::Capture
