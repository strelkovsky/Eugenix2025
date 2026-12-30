#pragma once

#include <chrono>
#include <deque>
#include <vector>
#include "Render/Vulkan/UploadBatch.h"
#include "Render/Vulkan/CommandState.h"
#include "App/SandboxApp.h"
#include "Render/Vulkan/Synchroniztion.h"
#include "Render/Vulkan/GpuTimestamps.h"
#include "Render/Capture/FrameCapture.h"
#include "Render/Capture/RenderDoc.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Capture/CameraRecorder.h"
#include "ImGuiLayer.h"
#include "ShaderReload.h"
#include "ResourceInspector.h"
#include "PassInspector.h"
#include "MemoryInspector.h"
#include "ResourceHistoryPanel.h"
#include "RenderStatsPanel.h"
#include "Benchmark/Recorder.h"

namespace Eugenix::Vulkan
{
    // A slot becomes writable again when its graphics submission completes.
    struct FrameContext
    {
        VkCommandBuffer commands{};
        VkSemaphore imageAvailable{};
        VkFence completed{};
        UploadBatch uploads;
        std::optional<RenderStats> submitted;
    };

    class VulkanSampleApp : public SandboxApp
    {
      public:
        // Configure before Run(), while no Vulkan handles have been allocated.
        void useSingleFrame()
        {
            if (!_commandPool)
                _frames.resize(1);
        }

        const VulkanConfig& requestedVulkan() const { return _config.vulkan; }

        void inspect(ResourceInspector::Selection selection)
        {
            _inspector.open = !selection.name.empty();
            _inspector.selected = std::move(selection);
        }

        void showMemory() { _memory.open = true; }
        void showPasses() { _passes.open = true; }
        void showPipelines() { _pipelines.open = true; }
        void showDraws() { _draws.open = true; }
        void showBuffers() { _buffers.select(); }
        void showHistory(std::string name) { _history.select(std::move(name)); }
        void showLifetimes(std::string name) { _history.lifetimes.select(std::move(name)); }
        void showGraph(std::string name) { _history.graph.select(std::move(name)); }
        void showSync(std::string name, bool pairs)
        {
            _history.sync.select(std::move(name), SyncAnalysis::none, pairs);
        }

        void hideUi() { _ui.visible = false; }
        void disableInstancing() { _panel.autoInstance = false; }

        void configureCapture(const Capture::Options& options, std::string_view key,
                              Capture::RenderDocOptions renderDoc = {})
        {
            _capture.configure(options, key);
            _renderDoc.configure(renderDoc, key, _capture.directory());
            if (_renderDoc.automated())
                _config.window.automated = true;
            if (_capture.offline() || _renderDoc.automated())
                _fixedStep = 1.f / options.fps;
        }

        Result<> configureCamera(const Capture::CameraOptions& options, std::string_view key, unsigned fps)
        {
            EX_TRY(_cameraRecorder.configure(options, key, _capture.directory(), fps, _frameLimit > 0));
            if (_cameraRecorder.automated())
                _fixedStep = 1.f / fps;
            return {};
        }

        void configureBenchmark(const Benchmark::Options& options, unsigned fps)
        {
            _benchmark.emplace(options, _frameLimit);
            _config.window.automated = true;
            _fixedStep = 1.f / fps;
            hideUi();
        }

        void configureVisualTest(unsigned fps)
        {
            _visualTest = true;
            _config.window.automated = true;
            _fixedStep = 1.f / fps;
        }

        void setFrameLimit(int count)
        {
            _frameLimit = count;
        }

      protected:
        VulkanSampleApp(const AppConfig& config, uint32_t count) : SandboxApp(config), _frames(count)
        {
            _config.vulkan.memoryBudget = config.vulkan.apiVersion >= VK_API_VERSION_1_1;
            _config.vulkan.cleanupPartialInit = true;
            _config.vulkan.waitIdlePerFrame = false;
        }

        uint32_t frameCount() const
        {
            return static_cast<uint32_t>(_frames.size());
        }
        // Called before resetting the current fence, only for edits to shared GPU state.
        Result<> waitForFrames() const
        {
            for (const auto& frame : _frames)
                EX_TRY(checkResult(vkWaitForFences(_device, 1, &frame.completed, VK_TRUE, UINT64_MAX),
                                   "vkWaitForFences"));
            return {};
        }

        // Timings belong to this completed submission, including its optional GPU query.
        virtual void onFrameComplete(RenderStats&, std::span<const double>) {}

        // Set before Run() to reserve additional timestamps per frame in flight.
        uint32_t _maxGpuCheckpoints{};

        Result<> gpuCheckpoint(VkCommandBuffer cmd)
        {
            return _timestamps.checkpoint(cmd, _frameIndex);
        }

        uint32_t _frameIndex{};
        RenderStats _stats;
        bool _visualTest{};
        Render::QueueDebug _queueDebug;
        ImGuiLayer _ui;
        PassInspector _passes;
        Capture::CameraRecorder _cameraRecorder;

        DebugUtils _debug;

        bool renderDocReady() const { return _renderDoc.ready(); }

        void markPass(VkCommandBuffer cmd, const char* label)
        {
            _fault.mark(cmd, label);
            _debug.pass(cmd, label);
        }

        void issueDraw(VkCommandBuffer cmd, uint32_t count, uint32_t instances, uint32_t first, uint32_t firstInstance)
        {
            _passes.calls.record(_pipelineCache.catalog, {DrawTrace::Kind::Draw, count, instances, first, firstInstance});
            vkCmdDraw(cmd, count, instances, first, firstInstance);
        }

        void issueIndexed(VkCommandBuffer cmd, uint32_t count, uint32_t instances, uint32_t first,
                          int32_t base, uint32_t firstInstance)
        {
            _passes.calls.record(_pipelineCache.catalog,
                                 {DrawTrace::Kind::Indexed, count, instances, first, firstInstance, base});
            vkCmdDrawIndexed(cmd, count, instances, first, base, firstInstance);
        }

        void issueIndirect(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, uint32_t count, uint32_t stride)
        {
            _passes.buffer(args);
            _passes.calls.record(_pipelineCache.catalog, {.kind = DrawTrace::Kind::Indirect, .count = count,
                                                         .stride = stride, .offset = offset}, args);
            vkCmdDrawIndexedIndirect(cmd, args, offset, count, stride);
        }

        void issueIndirectCount(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, VkBuffer counter,
                                VkDeviceSize countOffset, uint32_t capacity, uint32_t stride)
        {
            _passes.buffer(args);
            _passes.buffer(counter);
            _passes.calls.record(_pipelineCache.catalog, {.kind = DrawTrace::Kind::Count, .count = capacity,
                                                         .stride = stride, .offset = offset, .countOffset = countOffset},
                                 args, counter);
            vkCmdDrawIndexedIndirectCount(cmd, args, offset, counter, countOffset, capacity, stride);
        }

        void issueMeshIndirect(PFN_vkCmdDrawMeshTasksIndirectEXT drawMesh, VkCommandBuffer cmd, VkBuffer args,
                               VkDeviceSize offset, uint32_t count, uint32_t stride)
        {
            _passes.buffer(args);
            _passes.calls.record(_pipelineCache.catalog, {.kind = DrawTrace::Kind::Mesh, .count = count,
                                                         .stride = stride, .offset = offset}, args);
            drawMesh(cmd, args, offset, count, stride);
        }

        void issueDispatch(VkCommandBuffer cmd, uint32_t x, uint32_t y, uint32_t z)
        {
            _passes.calls.record(_pipelineCache.catalog, {.kind = DrawTrace::Kind::Dispatch, .groups = {x, y, z}});
            vkCmdDispatch(cmd, x, y, z);
        }

        void bindPipeline(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipeline pipeline)
        {
            _passes.calls.bind(_pipelineCache.catalog, pipeline);
            if (_commandState.pipeline(point, pipeline))
            {
                vkCmdBindPipeline(cmd, point, pipeline);
                _pipelineCache.catalog.bound(pipeline);
            }
        }

        void bindVertexBuffer(VkCommandBuffer cmd, uint32_t slot, VkBuffer buffer, VkDeviceSize offset)
        {
            _passes.buffer(buffer);
            _passes.calls.vertex(slot, buffer, offset);
            if (_commandState.vertex(slot, buffer, offset))
                vkCmdBindVertexBuffers(cmd, slot, 1, &buffer, &offset);
        }

        void bindIndexBuffer(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, VkIndexType type)
        {
            _passes.buffer(buffer);
            _passes.calls.index(buffer, offset, type);
            if (_commandState.index(buffer, offset, type))
                vkCmdBindIndexBuffer(cmd, buffer, offset, type);
        }

        Result<> attachUi(VkRenderPass pass)
        {
            return _ui.attach(_instance, _physicalDevice, _device, *_queueFamilyIndices.graphics,
                              _graphicsQueue, _swapchain.ImageFormat(), _swapchain.ImageCount(),
                              _config.vulkan.apiVersion, pass, _pipelineCache.handle());
        }

        ShaderReload _reload;
        virtual Result<size_t> applyShaders(const fs::path& directory, const std::set<std::string>& changed) = 0;

        bool reloadEnabled() const
        {
            return _reload.supported() && !_benchmark && !_visualTest && !_renderDoc.automated();
        }

        Result<> updateShaders()
        {
            if (!reloadEnabled())
                return {};

            const bool shortcut = ImGui::GetIO().KeyCtrl || _reload.bistro;
            if (shortcut && ImGui::IsKeyPressed(ImGuiKey_F5, false))
                _reload.request();
            if (shortcut && ImGui::IsKeyPressed(ImGuiKey_F6, false))
                _reload.watch = !_reload.watch;

            const bool failed = _reload.failed;
            EX_TRY(_reload.update(glfwGetTime(), [this](const auto& path, const auto& changed)
            {
                return applyShaders(path, changed);
            }));
            if (_reload.bistro)
            {
                if (!failed && _reload.failed)
                    showShaderError();
                return {};
            }

            if (_reload.panelVisible || _reload.watch)
            {
                const auto size = ImGui::GetIO().DisplaySize;
                ImGui::SetNextWindowPos({size.x * .5f, size.y - 12}, ImGuiCond_Appearing, {.5f, 1.f});
                ImGui::SetNextWindowSizeConstraints({0, 0}, {std::max(320.f, size.x - 24), size.y * .45f});
                ImGui::SetNextWindowBgAlpha(.94f);
                if (ImGui::Begin("GLSL##ShaderReload", _reload.watch ? nullptr : &_reload.panelVisible,
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_NoSavedSettings))
                {
                    if (ImGui::Button("Ctrl+F5  Reload"))
                        _reload.request();
                    ImGui::SameLine();
                    ImGui::Checkbox("Ctrl+F6  Watch", &_reload.watch);
                    if (!_reload.status.empty())
                    {
                        ImGui::PushTextWrapPos(420.f);
                        ImGui::TextColored(_reload.failed ? ImVec4(1, .4f, .3f, 1) : ImVec4(.6f, .9f, .7f, 1),
                                           "%s", _reload.status.c_str());
                        ImGui::PopTextWrapPos();
                    }
                }
                ImGui::End();
            }
            return {};
        }

        virtual void showShaderError() {}

        // A draw preview can request any indirect buffer after the last graph pass.
        bool inspectingBuffers() const { return _buffers.open; }

        bool inspectingImage(std::string_view name) const
        {
            return _inspector.open && _inspector.selected.name == name;
        }

        virtual void resources(ResourceCatalog&) {}

        void inspectFrame(VkCommandBuffer cmd)
        {
            if (_passes.recording() || _inspector.requested() || _buffers.requested())
            {
                // A sample may rebuild its targets during render. Resolve the name against the new objects.
                ResourceCatalog list;
                resources(list);
                if (_passes.recording())
                    _passes.finish(cmd, list);
                if (_buffers.requested())
                {
                    _buffers.record(list, _passes.calls.frame(), _pipelineCache.catalog, _device,
                                    _deviceMemoryProperties, cmd, _frameIndex, _capture.frame());
                    if (!_draws.open && !_history.recording())
                        _passes.calls = {};
                }
                if (_history.recording())
                    _history.finish(_device, list, _passes.calls, _draws.open);
                if (_inspector.requested())
                    _inspector.record(list, _device, _physicalDevice, _deviceMemoryProperties, cmd, _frameIndex);
            }
        }

        bool inspectorsEnabled() const
        {
            return _ui.visible && !_benchmark && !_visualTest && !_renderDoc.automated();
        }

        Result<> updateUi()
        {
            return _ui.update(
                [this]() -> Result<>
                {
                    const bool ctrl = ImGui::GetIO().KeyCtrl;
                    EX_TRY(cameraStatus(_cameraRecorder.beginFrame(ctrl && ImGui::IsKeyPressed(ImGuiKey_F9, false),
                                                                  ctrl && ImGui::IsKeyPressed(ImGuiKey_F10, false))));
                    EX_TRY(updateShaders());
                    EX_TRY(controls());
                    if (ImGui::GetIO().KeyCtrl)
                    {
                        if (ImGui::IsKeyPressed(ImGuiKey_F8, false))
                            _renderDoc.request();
                        if (ImGui::IsKeyPressed(ImGuiKey_F12, false))
                            _capture.requestScreenshot();
                        if (ImGui::IsKeyPressed(ImGuiKey_F11, false) && !_capture.offline())
                        {
                            _capture.toggleVideo();
                            updateCaptureTitle();
                        }
                    }
                    _panel.draw(_timestamps.supported(), _queueDebug, _pipelineCache,
                                reloadEnabled() && !_reload.bistro);
                    if (inspectorsEnabled())
                    {
                        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_F4, false))
                            _passes.open = !_passes.open;
                        _passes.draw(_inspector);
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_J, false))
                            _draws.open = !_draws.open;
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_G, false))
                        {
                            if (_buffers.open)
                                _buffers.open = false;
                            else
                                _buffers.select();
                        }
                        _draws.draw(_passes.calls, _capture.frame(), _pipelineCache.catalog, _pipelines, _inspector, _buffers);
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_P, false))
                            _pipelines.open = !_pipelines.open;
                        _pipelines.draw(_pipelineCache);
                        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_F3, false))
                            _inspector.open = !_inspector.open;
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_M, false))
                            _memory.open = !_memory.open;
                        if (_inspector.open || _memory.open || _buffers.open)
                        {
                            ResourceCatalog list;
                            resources(list);
                            if (_memory.open)
                                _memory.draw(_device, _physicalDevice, _deviceMemoryProperties,
                                             _config.vulkan.memoryBudget, list, _inspector);
                            if (_inspector.open)
                                _inspector.draw(list, _device, _deviceMemoryProperties,
                                                _frames[_frameIndex].commands, _frameIndex);
                            if (!_inspector.viewBuffer.empty())
                                _buffers.select(nullptr, std::exchange(_inspector.viewBuffer, {}));
                            _buffers.draw(list);
                            if (_buffers.needsTrace() && !_draws.open)
                                _passes.calls.start(_capture.frame());
                        }
                        if (!_inspector.viewHistory.empty())
                            _history.select(std::exchange(_inspector.viewHistory, {}));
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_H, false))
                        {
                            if (_history.open)
                                _history.open = false;
                            else
                                _history.select(_inspector.open ? _inspector.selected.name : std::string{});
                        }
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_N, false))
                        {
                            if (_history.graph.open)
                                _history.graph.open = false;
                            else
                                _history.graph.select();
                        }
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Y, false))
                        {
                            if (_history.sync.open)
                                _history.sync.open = false;
                            else
                                _history.sync.select();
                        }
                        if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_L, false))
                        {
                            if (_history.lifetimes.open)
                                _history.lifetimes.open = false;
                            else
                                _history.lifetimes.select();
                        }
                        _history.draw(_inspector, _draws);
                        if (_history.recording() && !_passes.calls.recording())
                            _passes.calls.start(_capture.frame());
                        EX_TRY(_passes.start(_physicalDevice, _device, *_queueFamilyIndices.graphics,
                                             frameCount(), _frames[_frameIndex].commands, _frameIndex,
                                             _capture.frame()));
                    }
                    return {};
                });
        }

        Result<> queueUpload(Texture* target, const void* data, size_t bytes)
        {
            return _uploads.add(_device, _deviceMemoryProperties, *target, data, bytes);
        }

        Result<> queueGeometry(Buffer& target, const void* data)
        {
            return _uploads.add(_device, _deviceMemoryProperties, target, data);
        }

      private:
        ResourceInspector _inspector;
        MemoryInspector _memory;
        PipelineInspector _pipelines;
        DrawInspector _draws;
        BufferView::Viewer _buffers;
        ResourceHistoryPanel _history;

        virtual Result<> controls()
        {
            return {};
        }

        virtual Result<> initializeResources() = 0;
        virtual Result<> createPresentation(bool formatChanged) = 0;
        virtual void releasePresentation() {}
        virtual Result<> recordFrame(const FrameContext& frame, uint32_t imageIndex) = 0;
        virtual void releaseResources() = 0;

        VkCommandPool _commandPool{};
        UploadBatch _uploads;
        GpuTimestamps _timestamps;
        CommandState _commandState;
        RenderStatsPanel _panel;
        Capture::FrameCapture _capture;
        Capture::RenderDoc _renderDoc;
        std::optional<Benchmark::Recorder> _benchmark;
        int _frameLimit{};
        bool _firstPresent = true;
        std::deque<FrameContext> _frames;
        // Presentation can outlive the graphics fence. Reuse this semaphore by acquired image.
        std::vector<VkSemaphore> _renderFinished;

        Result<> onInit() final
        {
            if (inspectorsEnabled())
                Memory::Tracker::attach(_device);
            _pipelineCache.catalog.enabled = inspectorsEnabled();
            EX_TRY(_reload.init());
            EX_TRY(_renderDoc.initialize(_instance));
            if (_debugUtilsEnabled && GetModuleHandleW(L"renderdoc.dll"))
                _debug.initialize(_instance, _device);

            VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            poolInfo.queueFamilyIndex = *_queueFamilyIndices.graphics;
            VkCommandPool pool{};
            EX_TRY(checkResult(vkCreateCommandPool(_device, &poolInfo, _allocator, &pool),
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
                EX_TRY(checkResult(vkAllocateCommandBuffers(_device, &allocInfo, &frame.commands),
                                   "vkAllocateCommandBuffers"));
                EX_ASSIGN(frame.imageAvailable, CreateSemaphore(_device, _allocator));
                EX_ASSIGN(frame.completed, CreateFence(_device, _allocator, VK_FENCE_CREATE_SIGNALED_BIT));
                if (_debug.namesEnabled())
                {
                    _debug.name(VK_OBJECT_TYPE_COMMAND_BUFFER, frame.commands, std::format("Frame commands [{}]", slot).c_str());
                    _debug.name(VK_OBJECT_TYPE_SEMAPHORE, frame.imageAvailable, std::format("Acquired [{}]", slot).c_str());
                    _debug.name(VK_OBJECT_TYPE_FENCE, frame.completed, std::format("Completed [{}]", slot).c_str());
                }
            }

            EX_TRY(_timestamps.initialize(_physicalDevice, _device, *_queueFamilyIndices.graphics,
                                          frameCount(), _maxGpuCheckpoints));
            _panel.visible = !_visualTest && _config.debug.showRenderStats;
            EX_TRY(_ui.initialize(_window.GetGLFWWindow()));
            if (_visualTest)
                ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
            EX_TRY(initializeResources());
            return initPresentation(true);
        }

        Result<> initPresentation(bool formatChanged)
        {
            _renderFinished.resize(_swapchain.ImageCount());
            for (auto& semaphore : _renderFinished)
                EX_ASSIGN(semaphore, CreateSemaphore(_device, _allocator));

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

        void destroyPresentation()
        {
            _history.reset();
            _buffers.detach();
            _draws.reset(_passes.calls);
            _passes.detach(_device);
            _inspector.detach(_device);
            _ui.detach();
            releasePresentation();
            for (auto semaphore : _renderFinished)
                vkDestroySemaphore(_device, semaphore, _allocator);
            _renderFinished.clear();
        }

        Result<> recreateSwapchain()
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

        bool _cameraActive{};

        void updateCaptureTitle(int64_t capturedFrame = -1)
        {
            std::string title = _capture.recording() ? "[REC] " : "";
            if (_cameraRecorder.active())
                title += _cameraRecorder.playing() ? "[Camera PLAY] " : "[Camera REC] ";
            if (capturedFrame >= 0)
                title += std::format("[RenderDoc saved frame {}] ", capturedFrame);
            title += _config.window.title;
            glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
        }

        Result<> cameraStatus(Result<> status)
        {
            if (!status)
            {
                _cameraRecorder.cancel();
                if (_cameraRecorder.automated())
                    return status;
                std::fprintf(stderr, "Camera: %s\n", status.error().message.c_str());
                _cameraActive = false;
                const auto title = "[Camera unavailable - see console] " + _config.window.title;
                glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
            }
            else if (_cameraActive != _cameraRecorder.active())
            {
                _cameraActive = _cameraRecorder.active();
                updateCaptureTitle();
            }
            return {};
        }

        Result<> checkRenderDoc(Result<> status)
        {
            if (status || _renderDoc.automated())
                return status;

            std::fprintf(stderr, "RenderDoc: %s\n", status.error().message.c_str());
            const auto title = "[RenderDoc unavailable - see console] " + _config.window.title;
            glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
            return {};
        }

        Result<> checkCapture(Result<> status)
        {
            if (status || _capture.automated() || status.error().result != VK_SUCCESS)
                return status;

            // An interactive file or codec error must not terminate the sample.
            _capture.cancel();
            std::fprintf(stderr, "Capture stopped: %s\n", status.error().message.c_str());
            const auto title = "[Capture failed - see console] " + _config.window.title;
            glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
            return {};
        }

        Result<> resolveFrame()
        {
            auto& submitted = _frames[_frameIndex].submitted;
            if (!submitted)
                return {};

            GpuTiming timing;
            EX_ASSIGN(timing, _timestamps.read(_device, _frameIndex));
            submitted->gpuMs = timing.frameMs;
            EX_TRY(_passes.complete(_device, _frameIndex, timing.frameMs, submitted->cpuMs));
            // Resolve GPU-written counters for this slot before publishing the completed frame.
            onFrameComplete(*submitted, timing.intervals);
            if (_benchmark)
                _benchmark->completed(*submitted);
            _panel.publish(*submitted);
            submitted.reset();
            return {};
        }

        Result<> finishBenchmark()
        {
            if (!_benchmark->allPresented())
                return fail(ErrorKind::InvalidState, "Benchmark interrupted before the last frame");

            // The device is idle. Start at the oldest slot so GPU results match their present intervals.
            for (unsigned i = 0; i < frameCount(); ++i)
            {
                EX_TRY(resolveFrame());
                _frameIndex = (_frameIndex + 1) % frameCount();
            }
            return _benchmark->save(_deviceProperties, _swapchain.Extent(), _swapchain.PresentMode(),
                                    frameCount(), enableValidationLayers);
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

            _fault.beginFrame(_frameIndex);
            auto& frame = _frames[_frameIndex];
            EX_TRY(checkResult(vkWaitForFences(_device, 1, &frame.completed, VK_TRUE, UINT64_MAX),
                               "vkWaitForFences"));

            _buffers.complete(_frameIndex);
            _inspector.complete(_device, _frameIndex);
            EX_TRY(checkCapture(_capture.complete(_frameIndex)));
            EX_TRY(resolveFrame());
            frame.uploads.clear();

            EX_TRY(checkRenderDoc(_renderDoc.begin(_capture.frame())));
            uint32_t imageIndex{};
            const auto acquired = vkAcquireNextImageKHR(_device, _swapchain.NativeHandle(), UINT64_MAX,
                                                        frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
            if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
            {
                _renderDoc.discard();
                EX_TRY(recreateSwapchain());
                return {};
            }
            if (acquired != VK_SUBOPTIMAL_KHR)
                EX_TRY(checkResult(acquired, "vkAcquireNextImageKHR"));

            EX_TRY(checkResult(vkResetCommandBuffer(frame.commands, 0), "vkResetCommandBuffer"));
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            _stats = {};
            _stats.queue.sortOpaque = _panel.sortOpaque;
            _stats.queue.autoInstance = _panel.autoInstance;
            _stats.queue.frustumCulling = _panel.frustumCulling;
            _stats.descriptorCacheEnabled = _panel.descriptorCacheEnabled;
            const auto start = std::chrono::steady_clock::now();
            EX_TRY(checkResult(vkBeginCommandBuffer(frame.commands, &begin), "vkBeginCommandBuffer"));
            _commandState = {};
            _commandState.stats.enabled = _panel.cacheEnabled;
            _timestamps.begin(frame.commands, _frameIndex);
            markPass(frame.commands, "Uploads");
            ResourceEvents::Scope events(_history.begin(), frame.commands);
            frame.uploads.swap(_uploads);
            EX_TRY(frame.uploads.record(frame.commands));
            markPass(frame.commands, "Sample");
            EX_TRY(recordFrame(frame, imageIndex));
            markPass(frame.commands, "Frame end");
            _stats.bindings = _commandState.stats;
            _timestamps.end(frame.commands, _frameIndex);
            EX_TRY(checkCapture(_capture.record(frame.commands, _frameIndex, _swapchain, imageIndex,
                                                _device, _deviceMemoryProperties)));
            _debug.endPass(frame.commands);
            EX_TRY(checkResult(vkEndCommandBuffer(frame.commands), "vkEndCommandBuffer"));
            _stats.cpuMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

            // A skipped acquire must leave the fence signaled.
            EX_TRY(checkResult(vkResetFences(_device, 1, &frame.completed), "vkResetFences"));
            EX_TRY(submitFrame(frame, _renderFinished[imageIndex]));
            _pipelineCache.catalog.submitted();
            _fault.submitted();
            _capture.submitted(_frameIndex);
            frame.submitted = _stats;
            const auto presented =
                _swapchain.Present(_device, _presentQueue, {_renderFinished[imageIndex]}, imageIndex);
            if (presented != VK_ERROR_OUT_OF_DATE_KHR && presented != VK_SUBOPTIMAL_KHR)
                EX_TRY(checkResult(presented, "vkQueuePresentKHR"));

            if (_renderDoc.active())
            {
                auto status = _renderDoc.end();
                if (status && !_renderDoc.automated())
                    updateCaptureTitle(_capture.frame() - 1);
                EX_TRY(checkRenderDoc(std::move(status)));
            }
            if (_benchmark && presented == VK_SUCCESS)
                _benchmark->presented();
            if (presented != VK_ERROR_OUT_OF_DATE_KHR)
                _fault.presented();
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

        Result<> submitFrame(const FrameContext& frame, VkSemaphore finished)
        {
            if (_config.vulkan.synchronization2)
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
                return checkResult(vkQueueSubmit2(_graphicsQueue, 1, &submit, frame.completed),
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

            return checkResult(vkQueueSubmit(_graphicsQueue, 1, &submit, frame.completed), "vkQueueSubmit");
        }

        Result<> onCleanup(bool idle) final
        {
            auto renderDoc = _renderDoc.finish();
            auto result = _capture.finish(idle);
            if (result && !renderDoc)
                result = std::move(renderDoc);
            if (_benchmark && idle && result)
                result = finishBenchmark();
            auto camera = _cameraRecorder.stop();
            if (result && !camera)
                result = std::move(camera);
            vkDestroyCommandPool(_device, _commandPool, _allocator);
            for (auto& frame : _frames)
            {
                frame.uploads.clear();
                vkDestroySemaphore(_device, frame.imageAvailable, _allocator);
                vkDestroyFence(_device, frame.completed, _allocator);
            }

            _uploads.clear();
            destroyPresentation();
            _ui.shutdown();
            _timestamps.shutdown(_device);
            releaseResources();
            _memory.shutdown(_device);
            if (_pipelines.open)
                std::printf("GPU pipelines shutdown: live=%zu\n", _pipelineCache.catalog.live().size());
            return result;
        }
    };
} // namespace Eugenix::Vulkan
