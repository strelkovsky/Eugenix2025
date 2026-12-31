#pragma once

#include "FrameContext.h"
#include "GpuLifetime.h"
#include "UploadBatch.h"
#include <deque>
#include <vector>

namespace Eugenix::Vulkan
{
    class DebugUtils;
    struct Swapchain;

    enum class PresentationStatus { Ready, Suboptimal, OutOfDate };

    // One graphics queue, one recording at a time. The device outlives this object.
    class FrameSubmission
    {
      public:
        FrameSubmission() = default;
        FrameSubmission(const FrameSubmission&) = delete;
        FrameSubmission& operator=(const FrameSubmission&) = delete;
        ~FrameSubmission();

        Status initialize(const VulkanDeviceInfo& vk, uint32_t count, const DebugUtils& debug);
        bool initialized() const { return _pool != VK_NULL_HANDLE; }
        Status attach(const Swapchain& swapchain, const DebugUtils& debug);
        Status waitIdle();
        GpuLifetime& lifetime() { return _lifetime; }
        const GpuLifetime& lifetime() const { return _lifetime; }

        // The caller drains presentation before detach or shutdown (unless the device was lost).
        void detach();
        void shutdown();

        Status waitForSlot(uint32_t slot);
        Status waitForFrames();
        Result<PresentationStatus> acquire();
        Result<FrameContext> begin();
        Status recordUploads();
        Status uploadNow(Texture& target, const void* data, size_t bytes);
        const UploadStats& uploadStats() const { return _staging.stats(); }
        Status end();
        Status submit();
        Result<PresentationStatus> present();

        Status queueUpload(Texture& target, const void* data, size_t bytes);
        Status queueGeometry(Buffer& target, const void* data);

      private:
        enum class Phase { Idle, Available, Acquired, Recording, Executable, Submitted, Failed };

        struct Slot
        {
            VkCommandBuffer commands{};
            VkSemaphore imageAvailable{};
            VkFence completed{};
            uint64_t serial{};
            UploadBatch uploads;
        };

        Status createSlots(uint32_t count, const DebugUtils& debug);
        Status wait(const Slot& slot);
        Status submitCommands(const Slot& slot, VkSemaphore finished) const;

        const VulkanDeviceInfo* _vk{};
        const Swapchain* _swapchain{};
        VkCommandPool _pool{};
        std::deque<Slot> _slots;
        // Presentation can outlive a graphics fence. Reuse this semaphore by acquired image.
        std::vector<VkSemaphore> _renderFinished;
        GpuLifetime _lifetime;
        StagingPool _staging;
        UploadBatch _pending;
        FrameContext _frame;
        Phase _phase = Phase::Idle;
        bool _uploadsRecorded{};
    };
} // namespace Eugenix::Vulkan
