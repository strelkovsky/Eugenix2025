#pragma once

#include <vector>
#include "App/SandboxApp.h"
#include "Render/Vulkan/Synchroniztion.h"

namespace Eugenix::Vulkan
{
    // A slot becomes writable again when its graphics submission completes.
    struct FrameContext
    {
        VkCommandBuffer commands{};
        VkSemaphore imageAvailable{};
        VkFence completed{};
    };

    class VulkanSampleApp : public SandboxApp
    {
      public:
        void setFrameLimit(int count)
        {
            _frameLimit = count;
        }

      protected:
        VulkanSampleApp(const AppConfig& config, uint32_t count) : SandboxApp(config), _frames(count)
        {
            _config.vulkan.cleanupPartialInit = true;
            _config.vulkan.waitIdlePerFrame = false;
        }

        uint32_t frameCount() const
        {
            return static_cast<uint32_t>(_frames.size());
        }
        uint32_t _frameIndex{};
        VkCommandPool _commandPool{};

      private:
        virtual Result<> initializeResources() = 0;
        virtual Result<> createPresentation(bool formatChanged) = 0;
        virtual void releasePresentation() = 0;
        virtual Result<> recordFrame(const FrameContext& frame, uint32_t imageIndex) = 0;
        virtual void releaseResources() = 0;

        int _frameLimit{};
        std::vector<FrameContext> _frames;
        // Presentation can outlive the graphics fence. Reuse this semaphore by acquired image.
        std::vector<VkSemaphore> _renderFinished;

        Result<> onInit() final
        {
            VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            poolInfo.queueFamilyIndex = *_queueFamilyIndices.graphics;
            VkCommandPool pool{};
            EX_TRY(checkResult(vkCreateCommandPool(_device, &poolInfo, _allocator, &pool),
                               "vkCreateCommandPool"));
            _commandPool = pool;

            VkCommandBufferAllocateInfo allocInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            allocInfo.commandPool = _commandPool;
            allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            allocInfo.commandBufferCount = 1;

            for (auto& frame : _frames)
            {
                EX_TRY(checkResult(vkAllocateCommandBuffers(_device, &allocInfo, &frame.commands),
                                   "vkAllocateCommandBuffers"));
                EX_ASSIGN(frame.imageAvailable, CreateSemaphore(_device, _allocator));
                EX_ASSIGN(frame.completed, CreateFence(_device, _allocator, VK_FENCE_CREATE_SIGNALED_BIT));
            }

            EX_TRY(initializeResources());
            return initPresentation(true);
        }

        Result<> initPresentation(bool formatChanged)
        {
            _renderFinished.resize(_swapchain.ImageCount());
            for (auto& semaphore : _renderFinished)
                EX_ASSIGN(semaphore, CreateSemaphore(_device, _allocator));

            return createPresentation(formatChanged);
        }

        void destroyPresentation()
        {
            releasePresentation();
            for (auto semaphore : _renderFinished)
                vkDestroySemaphore(_device, semaphore, _allocator);
            _renderFinished.clear();
        }

        Result<> recreateSwapchain()
        {
            while (!_window.ShouldClose())
            {
                int width{}, height{};
                glfwGetFramebufferSize(_window.GetGLFWWindow(), &width, &height);
                if (width > 0 && height > 0)
                    break;

                glfwWaitEvents();
            }
            if (_window.ShouldClose())
                return {};

            EX_TRY(checkResult(vkDeviceWaitIdle(_device), "vkDeviceWaitIdle"));
            const auto oldFormat = _swapchain.ImageFormat();
            destroyPresentation();
            _swapchain.Destroy(_device, _allocator);

            EX_TRY(_swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices,
                                     _allocator, _config.vulkan.forcedImageUsage,
                                     _config.vulkan.forcedPresentMode));

            EX_TRY(initPresentation(_swapchain.ImageFormat() != oldFormat));
            _window.ResetResizeFlag();
            return {};
        }

        Result<> onRender() final
        {
            if (_window.ShouldClose())
                return {};

            if (_window.WasResized())
            {
                EX_TRY(recreateSwapchain());
                return {};
            }

            const auto& frame = _frames[_frameIndex];
            EX_TRY(checkResult(vkWaitForFences(_device, 1, &frame.completed, VK_TRUE, UINT64_MAX),
                               "vkWaitForFences"));

            uint32_t imageIndex{};
            const auto acquired = vkAcquireNextImageKHR(_device, _swapchain.MativeHandle(), UINT64_MAX,
                                                        frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
            if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
            {
                EX_TRY(recreateSwapchain());
                return {};
            }
            if (acquired != VK_SUBOPTIMAL_KHR)
                EX_TRY(checkResult(acquired, "vkAcquireNextImageKHR"));

            EX_TRY(checkResult(vkResetCommandBuffer(frame.commands, 0), "vkResetCommandBuffer"));
            EX_TRY(recordFrame(frame, imageIndex));

            // A skipped acquire must leave the fence signaled.
            EX_TRY(checkResult(vkResetFences(_device, 1, &frame.completed), "vkResetFences"));
            EX_TRY(submitFrame(frame, _renderFinished[imageIndex]));
            const auto presented =
                _swapchain.Present(_device, _presentQueue, {_renderFinished[imageIndex]}, imageIndex);
            if (presented != VK_ERROR_OUT_OF_DATE_KHR && presented != VK_SUBOPTIMAL_KHR)
                EX_TRY(checkResult(presented, "vkQueuePresentKHR"));

            if (presented != VK_SUCCESS || acquired == VK_SUBOPTIMAL_KHR)
                EX_TRY(recreateSwapchain());

            _frameIndex = (_frameIndex + 1) % frameCount();
            if (_frameLimit > 0 && --_frameLimit == 0)
                glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
            return {};
        }

        Result<> submitFrame(const FrameContext& frame, VkSemaphore finished)
        {
            const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.waitSemaphoreCount = 1;
            submit.pWaitSemaphores = &frame.imageAvailable;
            submit.pWaitDstStageMask = &waitStage;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &frame.commands;
            submit.signalSemaphoreCount = 1;
            submit.pSignalSemaphores = &finished;

            return checkResult(vkQueueSubmit(_graphicsQueue, 1, &submit, frame.completed), "vkQueueSubmit");
        }

        void onCleanup() final
        {
            vkDestroyCommandPool(_device, _commandPool, _allocator);
            for (const auto& frame : _frames)
            {
                vkDestroySemaphore(_device, frame.imageAvailable, _allocator);
                vkDestroyFence(_device, frame.completed, _allocator);
            }

            destroyPresentation();
            releaseResources();
        }
    };
} // namespace Eugenix::Vulkan
