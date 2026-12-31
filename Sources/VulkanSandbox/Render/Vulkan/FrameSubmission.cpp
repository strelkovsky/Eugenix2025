#include "FrameSubmission.h"

#include "DebugUtils.h"
#include "Swapchain.h"
#include "Synchroniztion.h"
#include <format>

namespace Eugenix::Vulkan
{
    namespace
    {
        Result<PresentationStatus> presentationStatus(VkResult result, const char* operation)
        {
            switch (result)
            {
            case VK_SUCCESS:
                return PresentationStatus::Ready;
            case VK_SUBOPTIMAL_KHR:
                return PresentationStatus::Suboptimal;
            case VK_ERROR_OUT_OF_DATE_KHR:
                return PresentationStatus::OutOfDate;
            default:
                return fail(ErrorKind::Vulkan, operation, result);
            }
        }
    }

    FrameSubmission::~FrameSubmission()
    {
        shutdown();
    }

    Status FrameSubmission::initialize(const VulkanDeviceInfo& vk, uint32_t count, const DebugUtils& debug)
    {
        if (_vk || !count || !vk.device || !vk.graphicsQueue || !vk.presentQueue)
            return fail(ErrorKind::InvalidState, "Invalid frame submission initialization");

        _vk = &vk;
        auto status = createSlots(count, debug);
        if (!status)
            shutdown();
        return status;
    }

    Status FrameSubmission::createSlots(uint32_t count, const DebugUtils& debug)
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = _vk->graphicsFamily;
        VkCommandPool pool{};
        EX_TRY(checkResult(vkCreateCommandPool(_vk->device, &poolInfo, _vk->allocator, &pool),
                           "vkCreateCommandPool"));
        _pool = pool;
        debug.name(VK_OBJECT_TYPE_COMMAND_POOL, pool, "Frame command pool");

        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = pool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = count;
        std::vector<VkCommandBuffer> commands(count);
        EX_TRY(checkResult(vkAllocateCommandBuffers(_vk->device, &alloc, commands.data()), "vkAllocateCommandBuffers"));

        _slots.resize(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            auto& slot = _slots[i];
            slot.commands = commands[i];
            EX_ASSIGN(slot.imageAvailable, CreateSemaphore(_vk->device, _vk->allocator));
            EX_ASSIGN(slot.completed, CreateFence(_vk->device, _vk->allocator, VK_FENCE_CREATE_SIGNALED_BIT));
            if (debug.namesEnabled())
            {
                debug.name(VK_OBJECT_TYPE_COMMAND_BUFFER, slot.commands, std::format("Frame commands [{}]", i).c_str());
                debug.name(VK_OBJECT_TYPE_SEMAPHORE, slot.imageAvailable, std::format("Acquired [{}]", i).c_str());
                debug.name(VK_OBJECT_TYPE_FENCE, slot.completed, std::format("Completed [{}]", i).c_str());
            }
        }
        return {};
    }

    Status FrameSubmission::attach(const Swapchain& swapchain, const DebugUtils& debug)
    {
        if (!_vk || _phase != Phase::Idle || _swapchain || !swapchain.NativeHandle() || !swapchain.ImageCount())
            return fail(ErrorKind::InvalidState, "Invalid frame submission swapchain");

        _swapchain = &swapchain;
        _renderFinished.resize(swapchain.ImageCount());
        debug.name(VK_OBJECT_TYPE_SWAPCHAIN_KHR, swapchain.NativeHandle(), "Presentation");
        for (uint32_t i = 0; i < swapchain.ImageCount(); ++i)
        {
            auto semaphore = CreateSemaphore(_vk->device, _vk->allocator);
            if (!semaphore)
            {
                detach();
                return std::unexpected(std::move(semaphore.error()));
            }
            _renderFinished[i] = *semaphore;
            if (debug.namesEnabled())
            {
                const auto name = std::format("Swapchain image [{}]", i);
                debug.name(VK_OBJECT_TYPE_IMAGE, swapchain.Images()[i], name.c_str());
                debug.name(VK_OBJECT_TYPE_IMAGE_VIEW, swapchain.ImageViews()[i], name.c_str());
                debug.name(VK_OBJECT_TYPE_SEMAPHORE, *semaphore, std::format("Rendered [{}]", i).c_str());
            }
        }
        return {};
    }

    void FrameSubmission::detach()
    {
        // Presentation has already drained the device before replacing the swapchain.
        _lifetime.complete(_lifetime.stats().submitted);
        for (auto semaphore : _renderFinished)
            if (semaphore)
                vkDestroySemaphore(_vk->device, semaphore, _vk->allocator);
        _renderFinished.clear();
        _swapchain = nullptr;
    }

    void FrameSubmission::shutdown()
    {
        detach();
        if (_pool)
            vkDestroyCommandPool(_vk->device, _pool, _vk->allocator);
        for (auto& slot : _slots)
        {
            if (slot.imageAvailable)
                vkDestroySemaphore(_vk->device, slot.imageAvailable, _vk->allocator);
            if (slot.completed)
                vkDestroyFence(_vk->device, slot.completed, _vk->allocator);
        }
        _lifetime.shutdown();
        _slots.clear();
        _pending.clear();
        _staging.reset();
        _pool = {};
        _vk = nullptr;
        _frame = {};
        _phase = Phase::Idle;
    }

    Status FrameSubmission::waitIdle()
    {
        if (!_vk)
            return fail(ErrorKind::InvalidState, "Missing frame submission device");
        EX_TRY(checkResult(vkDeviceWaitIdle(_vk->device), "vkDeviceWaitIdle"));
        _lifetime.complete(_lifetime.stats().submitted);
        return {};
    }

    Status FrameSubmission::wait(const Slot& slot)
    {
        if (slot.serial <= _lifetime.stats().completed)
            return {};
        EX_TRY(checkResult(vkWaitForFences(_vk->device, 1, &slot.completed, VK_TRUE, UINT64_MAX), "vkWaitForFences"));
        _lifetime.complete(slot.serial);
        return {};
    }

    Status FrameSubmission::waitForFrames()
    {
        for (const auto& slot : _slots)
            EX_TRY(wait(slot));
        return {};
    }

    Status FrameSubmission::waitForSlot(uint32_t index)
    {
        if (_phase != Phase::Idle || !_swapchain || index >= _slots.size())
            return fail(ErrorKind::InvalidState, "Frame slot is unavailable");

        auto& slot = _slots[index];
        EX_TRY(wait(slot));
        slot.uploads.retire(_staging);
        _frame = {slot.commands, index, 0};
        _phase = Phase::Available;
        return {};
    }

    Result<PresentationStatus> FrameSubmission::acquire()
    {
        if (_phase != Phase::Available || !_swapchain)
            return fail(ErrorKind::InvalidState, "No available slot for acquisition");

        const auto result = vkAcquireNextImageKHR(_vk->device, _swapchain->NativeHandle(), UINT64_MAX,
                                                   _slots[_frame.slot].imageAvailable, VK_NULL_HANDLE, &_frame.imageIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
            _phase = Phase::Idle;
        else if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
        {
            _phase = Phase::Failed;
            EX_TRY(checkResult(vkResetCommandBuffer(_frame.commands, 0), "vkResetCommandBuffer"));
            _phase = Phase::Acquired;
        }
        else
            _phase = Phase::Failed;
        return presentationStatus(result, "vkAcquireNextImageKHR");
    }

    Result<FrameContext> FrameSubmission::begin()
    {
        if (_phase != Phase::Acquired)
            return fail(ErrorKind::InvalidState, "No acquired image to record");

        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        EX_TRY(checkResult(vkBeginCommandBuffer(_frame.commands, &begin), "vkBeginCommandBuffer"));
        _frame.serial = _lifetime.begin();
        _uploadsRecorded = false;
        _phase = Phase::Recording;
        return _frame;
    }

    Status FrameSubmission::queueUpload(Texture& target, const void* data, size_t bytes)
    {
        if (!_vk)
            return fail(ErrorKind::InvalidState, "No device for texture upload");
        return _pending.add(*_vk, _staging, target, data, bytes);
    }

    Status FrameSubmission::queueGeometry(Buffer& target, const void* data)
    {
        if (!_vk)
            return fail(ErrorKind::InvalidState, "No device for geometry upload");
        return _pending.add(*_vk, _staging, target, data);
    }

    Status FrameSubmission::recordUploads()
    {
        if (_phase != Phase::Recording || _uploadsRecorded)
            return fail(ErrorKind::InvalidState, "Invalid upload recording");

        auto& uploads = _slots[_frame.slot].uploads;
        uploads.swap(_pending);
        _uploadsRecorded = true;
        return uploads.record(_frame.commands);
    }

    // Inspector previews are produced during UI recording and sampled later in the same frame.
    // Append only to this slot. Late queueUpload requests still belong to the next frame.
    Status FrameSubmission::uploadNow(Texture& target, const void* data, size_t bytes)
    {
        if (_phase != Phase::Recording || !_uploadsRecorded)
            return fail(ErrorKind::InvalidState, "Immediate upload requires an active frame after recordUploads");
        auto& uploads = _slots[_frame.slot].uploads;
        EX_TRY(uploads.add(*_vk, _staging, target, data, bytes));
        return uploads.record(_frame.commands);
    }

    Status FrameSubmission::end()
    {
        if (_phase != Phase::Recording)
            return fail(ErrorKind::InvalidState, "No frame recording to end");
        EX_TRY(checkResult(vkEndCommandBuffer(_frame.commands), "vkEndCommandBuffer"));
        _phase = Phase::Executable;
        return {};
    }

    Status FrameSubmission::submit()
    {
        if (_phase != Phase::Executable || !_swapchain)
            return fail(ErrorKind::InvalidState, "Frame is not ready for submission");

        auto& slot = _slots[_frame.slot];
        // Never reset on a skipped acquire or a recording error. Only a successful submit arms the wait.
        _phase = Phase::Failed;
        EX_TRY(checkResult(vkResetFences(_vk->device, 1, &slot.completed), "vkResetFences"));
        EX_TRY(submitCommands(slot, _renderFinished[_frame.imageIndex]));
        slot.serial = _lifetime.submitted();
        _phase = Phase::Submitted;
        return {};
    }

    Result<PresentationStatus> FrameSubmission::present()
    {
        if (_phase != Phase::Submitted || !_swapchain)
            return fail(ErrorKind::InvalidState, "No submitted frame to present");

        const auto result = _swapchain->Present(_vk->presentQueue, _renderFinished[_frame.imageIndex], _frame.imageIndex);
        auto status = presentationStatus(result, "vkQueuePresentKHR");
        _phase = status ? Phase::Idle : Phase::Failed;
        return status;
    }

    Status FrameSubmission::submitCommands(const Slot& slot, VkSemaphore finished) const
    {
        if (_vk->enabled.synchronization2)
        {
            VkCommandBufferSubmitInfo command{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            command.commandBuffer = slot.commands;
            VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            wait.semaphore = slot.imageAvailable;
            wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            signal.semaphore = finished;
            signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
            submit.waitSemaphoreInfoCount = submit.commandBufferInfoCount =
                submit.signalSemaphoreInfoCount = 1;
            submit.pWaitSemaphoreInfos = &wait;
            submit.pCommandBufferInfos = &command;
            submit.pSignalSemaphoreInfos = &signal;
            return checkResult(vkQueueSubmit2(_vk->graphicsQueue, 1, &submit, slot.completed),
                               "vkQueueSubmit2");
        }

        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &slot.imageAvailable;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &slot.commands;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &finished;

        return checkResult(vkQueueSubmit(_vk->graphicsQueue, 1, &submit, slot.completed), "vkQueueSubmit");
    }
} // namespace Eugenix::Vulkan
