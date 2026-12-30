#pragma once

#include "FrameContext.h"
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

        Result<> initialize(const VulkanDeviceInfo& vk, uint32_t count, const DebugUtils& debug);
        bool initialized() const { return _pool != VK_NULL_HANDLE; }
        Result<> attach(const Swapchain& swapchain, const DebugUtils& debug);
        Result<> waitIdle() const;

        // The caller drains presentation before detach or shutdown (unless the device was lost).
        void detach();
        void shutdown();

        Result<> waitForSlot(uint32_t slot);
        Result<> waitForFrames() const;
        Result<PresentationStatus> acquire();
        Result<FrameContext> begin();
        Result<> recordUploads();
        Result<> end();
        Result<> submit();
        Result<PresentationStatus> present();

        Result<> queueUpload(Texture& target, const void* data, size_t bytes);
        Result<> queueGeometry(Buffer& target, const void* data);

      private:
        enum class Phase { Idle, Available, Acquired, Recording, Executable, Submitted, Failed };

        struct Slot
        {
            VkCommandBuffer commands{};
            VkSemaphore imageAvailable{};
            VkFence completed{};
            bool inFlight{};
            UploadBatch uploads;
        };

        Result<> createSlots(uint32_t count, const DebugUtils& debug);
        Result<> wait(const Slot& slot) const;
        Result<> submitCommands(const Slot& slot, VkSemaphore finished) const;

        const VulkanDeviceInfo* _vk{};
        const Swapchain* _swapchain{};
        VkCommandPool _pool{};
        std::deque<Slot> _slots;
        // Presentation can outlive a graphics fence. Reuse this semaphore by acquired image.
        std::vector<VkSemaphore> _renderFinished;
        UploadBatch _pending;
        FrameContext _frame;
        Phase _phase = Phase::Idle;
        bool _uploadsRecorded{};
    };
} // namespace Eugenix::Vulkan
