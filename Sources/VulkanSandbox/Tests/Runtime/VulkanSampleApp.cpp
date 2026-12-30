#include "SampleRuntime.h"

#include "Render/Vulkan/Synchroniztion.h"
#include <chrono>
#include <cstdio>
#include <format>
#include <utility>

namespace Eugenix::Vulkan
{
    VulkanSampleApp::VulkanSampleApp(const AppConfig& config, uint32_t count)
        : SandboxApp(config), _runtime(std::make_unique<Runtime>()), _frames(count)
    {
        _config.vulkan.memoryBudget = config.vulkan.apiVersion >= VK_API_VERSION_1_1;
        _config.vulkan.cleanupPartialInit = true;
        _config.vulkan.waitIdlePerFrame = false;
    }

    VulkanSampleApp::~VulkanSampleApp() = default;

    void VulkanSampleApp::useSingleFrame()
    {
        if (!_commandPool)
            _frames.resize(1);
    }

    void VulkanSampleApp::setFrameLimit(int count)
    {
        _frameLimit = count;
    }

    Result<> VulkanSampleApp::waitForFrames() const
    {
        for (const auto& frame : _frames)
            EX_TRY(checkResult(vkWaitForFences(_vk.device, 1, &frame.completed, VK_TRUE, UINT64_MAX),
                               "vkWaitForFences"));
        return {};
    }

    Result<> VulkanSampleApp::queueUpload(Texture* target, const void* data, size_t bytes)
    {
        return _uploads.add(_vk.device, _vk.memory, *target, data, bytes);
    }

    Result<> VulkanSampleApp::queueGeometry(Buffer& target, const void* data)
    {
        return _uploads.add(_vk.device, _vk.memory, target, data);
    }

    Result<> VulkanSampleApp::onInit()
    {
        if (inspectorsEnabled())
            Memory::Tracker::attach(_vk.device);
        _pipelineCache.catalog.enabled = inspectorsEnabled();
        EX_TRY(_reload.init());
        EX_TRY(_runtime->renderDoc.initialize(_vk.instance));
        if (_vk.debugUtils && GetModuleHandleW(L"renderdoc.dll"))
            _debug.initialize(_vk.instance, _vk.device);

        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = _vk.graphicsFamily;
        VkCommandPool pool{};
        EX_TRY(checkResult(vkCreateCommandPool(_vk.device, &poolInfo, _vk.allocator, &pool),
                           "vkCreateCommandPool"));
        _commandPool = pool;
        _debug.name(VK_OBJECT_TYPE_COMMAND_POOL, pool, "Frame command pool");

        VkCommandBufferAllocateInfo allocInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocInfo.commandPool = _commandPool;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;

        for (uint32_t slot = 0; slot < frameCount(); ++slot)
        {
            auto& frame = _frames[slot];
            EX_TRY(checkResult(vkAllocateCommandBuffers(_vk.device, &allocInfo, &frame.commands),
                               "vkAllocateCommandBuffers"));
            EX_ASSIGN(frame.imageAvailable, CreateSemaphore(_vk.device, _vk.allocator));
            EX_ASSIGN(frame.completed, CreateFence(_vk.device, _vk.allocator, VK_FENCE_CREATE_SIGNALED_BIT));
            if (_debug.namesEnabled())
            {
                _debug.name(VK_OBJECT_TYPE_COMMAND_BUFFER, frame.commands, std::format("Frame commands [{}]", slot).c_str());
                _debug.name(VK_OBJECT_TYPE_SEMAPHORE, frame.imageAvailable, std::format("Acquired [{}]", slot).c_str());
                _debug.name(VK_OBJECT_TYPE_FENCE, frame.completed, std::format("Completed [{}]", slot).c_str());
            }
        }

        EX_TRY(_timestamps.initialize(_vk, frameCount(), _maxGpuCheckpoints));
        _runtime->panel.visible = !_visualTest && _config.debug.showRenderStats;
        EX_TRY(_ui.initialize(_window.GetGLFWWindow()));
        if (_visualTest)
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
        EX_TRY(initializeResources());
        return initPresentation(true);
    }

    Result<> VulkanSampleApp::initPresentation(bool formatChanged)
    {
        _renderFinished.resize(_swapchain.ImageCount());
        for (auto& semaphore : _renderFinished)
            EX_ASSIGN(semaphore, CreateSemaphore(_vk.device, _vk.allocator));

        if (_debug.namesEnabled())
        {
            _debug.name(VK_OBJECT_TYPE_SWAPCHAIN_KHR, _swapchain.NativeHandle(), "Presentation");
            for (uint32_t i = 0; i < _swapchain.ImageCount(); ++i)
            {
                const auto name = std::format("Swapchain image [{}]", i);
                _debug.name(VK_OBJECT_TYPE_IMAGE, _swapchain.Images()[i], name.c_str());
                _debug.name(VK_OBJECT_TYPE_IMAGE_VIEW, _swapchain.ImageViews()[i], name.c_str());
                _debug.name(VK_OBJECT_TYPE_SEMAPHORE, _renderFinished[i], std::format("Rendered [{}]", i).c_str());
            }
        }
        return createPresentation(formatChanged);
    }

    void VulkanSampleApp::destroyPresentation()
    {
        auto& tools = *_runtime;
        tools.history.reset();
        tools.buffers.detach();
        tools.draws.reset(_passes.calls);
        _passes.detach(_vk.device);
        tools.inspector.detach(_vk.device);
        _ui.detach();
        releasePresentation();
        for (auto semaphore : _renderFinished)
            vkDestroySemaphore(_vk.device, semaphore, _vk.allocator);
        _renderFinished.clear();
    }

    Result<> VulkanSampleApp::recreateSwapchain()
    {
        if (_config.window.automated)
            return fail(ErrorKind::InvalidState, "Swapchain changed during automated capture");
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

        EX_TRY(checkResult(vkDeviceWaitIdle(_vk.device), "vkDeviceWaitIdle"));
        const auto oldFormat = _swapchain.ImageFormat();
        destroyPresentation();
        _swapchain.Destroy(_vk.device, _vk.allocator);

        EX_TRY(_swapchain.Create(_vk, _window));

        EX_TRY(initPresentation(_swapchain.ImageFormat() != oldFormat));
        _window.ResetResizeFlag();
        return {};
    }

    Result<> VulkanSampleApp::resolveFrame()
    {
        auto& submitted = _frames[_frameIndex].submitted;
        if (!submitted)
            return {};

        GpuTiming timing;
        EX_ASSIGN(timing, _timestamps.read(_vk.device, _frameIndex));
        submitted->gpuMs = timing.frameMs;
        EX_TRY(_passes.complete(_vk.device, _frameIndex, timing.frameMs, submitted->cpuMs));
        // Resolve GPU-written counters for this slot before publishing the completed frame.
        onFrameComplete(*submitted, timing.intervals);
        if (_runtime->benchmark)
            _runtime->benchmark->completed(*submitted);
        _runtime->panel.publish(*submitted);
        submitted.reset();
        return {};
    }

    Result<> VulkanSampleApp::finishBenchmark()
    {
        if (!_runtime->benchmark->allPresented())
            return fail(ErrorKind::InvalidState, "Benchmark interrupted before the last frame");

        // The device is idle. Start at the oldest slot so GPU results match their present intervals.
        for (unsigned i = 0; i < frameCount(); ++i)
        {
            EX_TRY(resolveFrame());
            _frameIndex = (_frameIndex + 1) % frameCount();
        }
        return _runtime->benchmark->save(_vk.properties, _swapchain.Extent(), _swapchain.PresentMode(),
                                frameCount(), _vk.validation);
    }

    Result<> VulkanSampleApp::onRender()
    {
        auto& tools = *_runtime;
        if (_window.ShouldClose())
            return {};

        if (_window.WasResized())
        {
            EX_TRY(recreateSwapchain());
            return {};
        }

        deviceFault().beginFrame(_frameIndex);
        auto& frame = _frames[_frameIndex];
        EX_TRY(checkResult(vkWaitForFences(_vk.device, 1, &frame.completed, VK_TRUE, UINT64_MAX),
                           "vkWaitForFences"));

        tools.buffers.complete(_frameIndex);
        tools.inspector.complete(_vk.device, _frameIndex);
        EX_TRY(checkCapture(tools.capture.complete(_frameIndex)));
        EX_TRY(resolveFrame());
        frame.uploads.clear();

        EX_TRY(checkRenderDoc(tools.renderDoc.begin(tools.capture.frame())));
        uint32_t imageIndex{};
        const auto acquired = vkAcquireNextImageKHR(_vk.device, _swapchain.NativeHandle(), UINT64_MAX,
                                                    frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
        {
            tools.renderDoc.discard();
            EX_TRY(recreateSwapchain());
            return {};
        }
        if (acquired != VK_SUBOPTIMAL_KHR)
            EX_TRY(checkResult(acquired, "vkAcquireNextImageKHR"));

        EX_TRY(checkResult(vkResetCommandBuffer(frame.commands, 0), "vkResetCommandBuffer"));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        _stats = {};
        _stats.queue.sortOpaque = tools.panel.sortOpaque;
        _stats.queue.autoInstance = tools.panel.autoInstance;
        _stats.queue.frustumCulling = tools.panel.frustumCulling;
        _stats.descriptorCacheEnabled = tools.panel.descriptorCacheEnabled;
        const auto start = std::chrono::steady_clock::now();
        EX_TRY(checkResult(vkBeginCommandBuffer(frame.commands, &begin), "vkBeginCommandBuffer"));
        _commandState = {};
        _commandState.stats.enabled = tools.panel.cacheEnabled;
        _timestamps.begin(frame.commands, _frameIndex);
        markPass(frame.commands, "Uploads");
        ResourceEvents::Scope events(tools.history.begin(), frame.commands);
        frame.uploads.swap(_uploads);
        EX_TRY(frame.uploads.record(frame.commands));
        markPass(frame.commands, "Sample");
        EX_TRY(recordFrame(frame, imageIndex));
        markPass(frame.commands, "Frame end");
        _stats.bindings = _commandState.stats;
        _timestamps.end(frame.commands, _frameIndex);
        EX_TRY(checkCapture(tools.capture.record(frame.commands, _frameIndex, _swapchain, imageIndex,
                                            _vk.device, _vk.memory)));
        _debug.endPass(frame.commands);
        EX_TRY(checkResult(vkEndCommandBuffer(frame.commands), "vkEndCommandBuffer"));
        _stats.cpuMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

        // A skipped acquire must leave the fence signaled.
        EX_TRY(checkResult(vkResetFences(_vk.device, 1, &frame.completed), "vkResetFences"));
        EX_TRY(submitFrame(frame, _renderFinished[imageIndex]));
        _pipelineCache.catalog.submitted();
        deviceFault().submitted();
        tools.capture.submitted(_frameIndex);
        frame.submitted = _stats;
        const auto presented =
            _swapchain.Present(_vk.presentQueue, {_renderFinished[imageIndex]}, imageIndex);
        if (presented != VK_ERROR_OUT_OF_DATE_KHR && presented != VK_SUBOPTIMAL_KHR)
            EX_TRY(checkResult(presented, "vkQueuePresentKHR"));

        if (tools.renderDoc.active())
        {
            auto status = tools.renderDoc.end();
            if (status && !tools.renderDoc.automated())
                updateCaptureTitle(tools.capture.frame() - 1);
            EX_TRY(checkRenderDoc(std::move(status)));
        }
        if (tools.benchmark && presented == VK_SUCCESS)
            tools.benchmark->presented();
        if (presented != VK_ERROR_OUT_OF_DATE_KHR)
            deviceFault().presented();
        if (_firstPresent && presented != VK_ERROR_OUT_OF_DATE_KHR)
        {
            _firstPresent = false;
            const auto elapsed = std::chrono::steady_clock::now() - _runStart;
            std::printf("Startup first present %.3f ms\n", std::chrono::duration<double, std::milli>(elapsed).count());
        }
        if (presented != VK_SUCCESS || acquired == VK_SUBOPTIMAL_KHR)
            EX_TRY(recreateSwapchain());

        _frameIndex = (_frameIndex + 1) % frameCount();
        EX_TRY(cameraStatus(_cameraRecorder.submitted()));
        if (_cameraRecorder.finished() || (_frameLimit > 0 && --_frameLimit == 0))
            glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
        return {};
    }

    Result<> VulkanSampleApp::submitFrame(const FrameContext& frame, VkSemaphore finished)
    {
        if (_vk.enabled.synchronization2)
        {
            VkCommandBufferSubmitInfo command{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            command.commandBuffer = frame.commands;
            VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            wait.semaphore = frame.imageAvailable;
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
            return checkResult(vkQueueSubmit2(_vk.graphicsQueue, 1, &submit, frame.completed),
                               "vkQueueSubmit2");
        }

        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.imageAvailable;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &frame.commands;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &finished;

        return checkResult(vkQueueSubmit(_vk.graphicsQueue, 1, &submit, frame.completed), "vkQueueSubmit");
    }

    Result<> VulkanSampleApp::onCleanup(bool idle)
    {
        auto& tools = *_runtime;
        auto renderDoc = tools.renderDoc.finish();
        auto result = tools.capture.finish(idle);
        if (result && !renderDoc)
            result = std::move(renderDoc);
        if (tools.benchmark && idle && result)
            result = finishBenchmark();
        auto camera = _cameraRecorder.stop();
        if (result && !camera)
            result = std::move(camera);
        vkDestroyCommandPool(_vk.device, _commandPool, _vk.allocator);
        for (auto& frame : _frames)
        {
            frame.uploads.clear();
            vkDestroySemaphore(_vk.device, frame.imageAvailable, _vk.allocator);
            vkDestroyFence(_vk.device, frame.completed, _vk.allocator);
        }

        _uploads.clear();
        destroyPresentation();
        _ui.shutdown();
        _timestamps.shutdown(_vk.device);
        releaseResources();
        tools.memory.shutdown(_vk.device);
        if (tools.pipelines.open)
            std::printf("GPU pipelines shutdown: live=%zu\n", _pipelineCache.catalog.live().size());
        return result;
    }
} // namespace Eugenix::Vulkan
