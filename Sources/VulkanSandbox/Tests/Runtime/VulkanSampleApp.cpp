#include "SampleRuntime.h"

#include <chrono>
#include <cstdio>
#include <utility>

namespace Eugenix::Vulkan
{
    VulkanSampleApp::VulkanSampleApp(const AppConfig& config, uint32_t count)
        : SandboxApp(config), _runtime(std::make_unique<Runtime>()), _frameCount(count)
    {
        _config.vulkan.memoryBudget = config.vulkan.apiVersion >= VK_API_VERSION_1_1;
        _config.vulkan.cleanupPartialInit = true;
        _config.vulkan.waitIdlePerFrame = false;
    }

    VulkanSampleApp::~VulkanSampleApp() = default;

    void VulkanSampleApp::useSingleFrame()
    {
        if (!_runtime->submission.initialized())
            _frameCount = 1;
    }

    void VulkanSampleApp::setFrameLimit(int count)
    {
        _frameLimit = count;
    }

    GpuLifetime& VulkanSampleApp::gpuLifetime()
    {
        return _runtime->submission.lifetime();
    }

    Status VulkanSampleApp::waitForFrames() const
    {
        return _runtime->submission.waitForFrames();
    }

    Status VulkanSampleApp::queueUpload(Texture* target, const void* data, size_t bytes)
    {
        if (!target)
            return fail(ErrorKind::InvalidState, "Missing upload texture");
        return _runtime->submission.queueUpload(*target, data, bytes);
    }

    Status VulkanSampleApp::queueGeometry(Buffer& target, const void* data)
    {
        return _runtime->submission.queueGeometry(target, data);
    }

    Status VulkanSampleApp::onInit()
    {
        if (inspectorsEnabled())
            Memory::Tracker::attach(_vk.device);
        _pipelineCache.catalog.enabled = inspectorsEnabled();
        EX_TRY(_reload.init());
        EX_TRY(_runtime->renderDoc.initialize(_vk.instance));
        if (_vk.debugUtils && GetModuleHandleW(L"renderdoc.dll"))
            _debug.initialize(_vk.instance, _vk.device);

        EX_TRY(_runtime->submission.initialize(_vk, frameCount(), _debug));
        _runtime->submitted.resize(frameCount());
        EX_TRY(_timestamps.initialize(_vk, frameCount(), _maxGpuCheckpoints));
        _runtime->panel.visible = !_visualTest && _config.debug.showRenderStats;
        EX_TRY(_ui.initialize(_window.GetGLFWWindow()));
        if (_visualTest)
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
        EX_TRY(_samplerCache.init(_vk));
        EX_TRY(initializeResources());
        return _presentation.attach(*this);
    }

    Status VulkanSampleApp::attachPresentation(bool formatChanged)
    {
        EX_TRY(_runtime->submission.attach(_swapchain, _debug));
        return createPresentation(formatChanged);
    }

    void VulkanSampleApp::detachPresentation()
    {
        auto& tools = *_runtime;
        tools.history.reset();
        tools.buffers.detach();
        tools.draws.reset(_passes.calls);
        _passes.detach();
        tools.inspector.detach();
        _ui.detach();
        releasePresentation();
        tools.submission.detach();
    }

    Status VulkanSampleApp::resolveFrame()
    {
        auto& submitted = _runtime->submitted[_frameIndex];
        if (!submitted)
            return {};

        GpuTiming timing;
        EX_ASSIGN(timing, _timestamps.read(_frameIndex));
        submitted->gpuMs = timing.frameMs;
        EX_TRY(_passes.complete(_frameIndex, timing.frameMs, submitted->cpuMs));
        // Resolve GPU-written counters for this slot before publishing the completed frame.
        onFrameComplete(*submitted, timing.intervals);
        if (_runtime->benchmark)
            _runtime->benchmark->completed(*submitted);
        _runtime->panel.publish(*submitted);
        submitted.reset();
        return {};
    }

    Status VulkanSampleApp::finishBenchmark()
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

    Status VulkanSampleApp::onRender()
    {
        auto& tools = *_runtime;
        deviceFault().beginFrame(_frameIndex);
        auto& submission = tools.submission;
        EX_TRY(submission.waitForSlot(_frameIndex));

        tools.buffers.complete(_frameIndex);
        tools.inspector.complete(_frameIndex, submission.lifetime().stats().completed);
        EX_TRY(checkCapture(tools.capture.complete(_frameIndex)));
        EX_TRY(resolveFrame());

        EX_TRY(checkRenderDoc(tools.renderDoc.begin(tools.capture.frame())));
        PresentationStatus acquired;
        EX_ASSIGN(acquired, submission.acquire());
        if (acquired == PresentationStatus::OutOfDate)
        {
            tools.renderDoc.discard();
            return _presentation.requestRebuild();
        }

        _stats = {};
        _stats.queue.sortOpaque = tools.panel.sortOpaque;
        _stats.queue.autoInstance = tools.panel.autoInstance;
        _stats.queue.frustumCulling = tools.panel.frustumCulling;
        _stats.descriptorCacheEnabled = tools.panel.descriptorCacheEnabled;
        const auto start = std::chrono::steady_clock::now();
        FrameContext frame;
        EX_ASSIGN(frame, submission.begin());
        EX_TRY(_timestamps.begin(frame.commands, frame.slot));
        ProfilingEncoder::Labels labels(_debug);
        markPass(frame.commands, "Uploads");
        ResourceEvents::Scope events(tools.history.begin(), frame.commands);
        EX_TRY(submission.recordUploads());
        markPass(frame.commands, "Sample");
        EX_TRY(_encoder.record(frame.commands, tools.panel.cacheEnabled, [&] { return recordFrame(frame); }));
        markPass(frame.commands, "Frame end");
        EX_TRY(_timestamps.end(frame.commands, frame.slot));
        EX_TRY(checkCapture(tools.capture.record(frame.commands, frame.slot, _swapchain, frame.imageIndex,
                                                 _vk.device, _vk.memory)));
        labels.finish();
        EX_TRY(submission.end());
        _stats.cpuMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

        EX_TRY(submission.submit());
        _pipelineCache.catalog.submitted();
        deviceFault().submitted();
        tools.capture.submitted(frame.slot);
        tools.submitted[frame.slot] = _stats;
        PresentationStatus presented;
        EX_ASSIGN(presented, submission.present());

        if (tools.renderDoc.active())
        {
            auto status = tools.renderDoc.end();
            if (status && !tools.renderDoc.automated())
                updateCaptureTitle(tools.capture.frame() - 1);
            EX_TRY(checkRenderDoc(std::move(status)));
        }
        if (tools.benchmark && presented == PresentationStatus::Ready)
            tools.benchmark->presented();
        if (presented != PresentationStatus::OutOfDate)
            deviceFault().presented();
        if (_firstPresent && presented != PresentationStatus::OutOfDate)
        {
            _firstPresent = false;
            const auto elapsed = std::chrono::steady_clock::now() - _runStart;
            std::printf("Startup first present %.3f ms\n", std::chrono::duration<double, std::milli>(elapsed).count());
        }
        if (presented != PresentationStatus::Ready || acquired == PresentationStatus::Suboptimal)
            EX_TRY(_presentation.requestRebuild());

        _frameIndex = (_frameIndex + 1) % frameCount();
        EX_TRY(cameraStatus(_cameraRecorder.submitted()));
        if (_cameraRecorder.finished() || (_frameLimit > 0 && --_frameLimit == 0))
            glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
        return {};
    }

    Status VulkanSampleApp::onCleanup(bool idle)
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
        _presentation.detach();
        if (tools.memory.open)
        {
            const auto& lifetime = tools.submission.lifetime();
            const auto& stats = lifetime.stats();
            std::printf("GPU lifetime | submitted=%llu completed=%llu pending=%zu peak=%llu deferred=%llu released=%llu\n",
                        stats.submitted, stats.completed, lifetime.pending(), stats.peakPending, stats.deferred, stats.released);
            const auto& uploads = tools.submission.uploadStats();
            std::printf("GPU uploads | requests=%llu bytes=%llu allocations=%llu reused=%llu cached=%llu\n",
                        uploads.requests, uploads.bytes, uploads.allocations, uploads.reused, uploads.cachedBytes);
        }
        tools.submission.shutdown();
        tools.submitted.clear();
        _ui.shutdown();
        _timestamps.shutdown();
        releaseResources();
        _samplerCache.reset();
        tools.memory.shutdown(_vk.device);
        if (tools.pipelines.open)
            std::printf("GPU pipelines shutdown: live=%zu\n", _pipelineCache.catalog.live().size());
        return result;
    }
} // namespace Eugenix::Vulkan
