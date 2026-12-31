#include "SampleRuntime.h"

#include <cstdio>
#include <format>
#include <utility>

namespace Eugenix::Vulkan
{
    void VulkanSampleApp::inspect(ResourceSelection selection)
    {
        _runtime->inspector.open = !selection.name.empty();
        _runtime->inspector.selected = std::move(selection);
    }

    void VulkanSampleApp::showMemory()
    {
        _runtime->memory.open = true;
    }

    void VulkanSampleApp::showPasses()
    {
        _passes.open = true;
    }

    void VulkanSampleApp::showPipelines()
    {
        _runtime->pipelines.open = true;
    }

    void VulkanSampleApp::showDraws()
    {
        _runtime->draws.open = true;
    }

    void VulkanSampleApp::showBuffers()
    {
        _runtime->buffers.select();
    }

    void VulkanSampleApp::showHistory(std::string name)
    {
        _runtime->history.select(std::move(name));
    }

    void VulkanSampleApp::showLifetimes(std::string name)
    {
        _runtime->history.lifetimes.select(std::move(name));
    }

    void VulkanSampleApp::showGraph(std::string name)
    {
        _runtime->history.graph.select(std::move(name));
    }

    void VulkanSampleApp::showSync(std::string name, bool pairs)
    {
        _runtime->history.sync.select(std::move(name), SyncAnalysis::none, pairs);
    }

    void VulkanSampleApp::disableInstancing()
    {
        _runtime->panel.autoInstance = false;
    }

    void VulkanSampleApp::configureCapture(const Capture::Options& options, std::string_view key,
                                           Capture::RenderDocOptions renderDoc)
    {
        auto& tools = *_runtime;
        tools.capture.configure(options, key);
        tools.renderDoc.configure(renderDoc, key, tools.capture.directory());
        if (tools.renderDoc.automated())
            _config.window.automated = true;
        if (tools.capture.offline() || tools.renderDoc.automated())
            _fixedStep = 1.f / options.fps;
    }

    Status VulkanSampleApp::configureCamera(const Capture::CameraOptions& options, std::string_view key, unsigned fps)
    {
        EX_TRY(_cameraRecorder.configure(options, key, _runtime->capture.directory(), fps, _frameLimit > 0));
        if (_cameraRecorder.automated())
            _fixedStep = 1.f / fps;
        return {};
    }

    void VulkanSampleApp::configureBenchmark(const Benchmark::Options& options, unsigned fps)
    {
        _runtime->benchmark.emplace(options, _frameLimit);
        _config.window.automated = true;
        _fixedStep = 1.f / fps;
        hideUi();
    }

    void VulkanSampleApp::configureVisualTest(unsigned fps)
    {
        _visualTest = true;
        _config.window.automated = true;
        _fixedStep = 1.f / fps;
    }

    bool VulkanSampleApp::renderDocReady() const
    {
        return _runtime->renderDoc.ready();
    }

    Status VulkanSampleApp::attachUi(VkRenderPass pass)
    {
        return _ui.attach(_vk.instance, _vk.physicalDevice, _vk.device, _vk.graphicsFamily,
                          _vk.graphicsQueue, _swapchain.ImageFormat(), _swapchain.ImageCount(),
                          _vk.enabled.apiVersion, pass, _pipelineCache.handle());
    }

    bool VulkanSampleApp::reloadEnabled() const
    {
        return _reload.supported() && !_runtime->benchmark && !_visualTest && !_runtime->renderDoc.automated();
    }

    Status VulkanSampleApp::updateShaders()
    {
        if (!reloadEnabled())
            return {};

        const bool shortcut = ImGui::GetIO().KeyCtrl || _reload.bistro;
        if (shortcut && ImGui::IsKeyPressed(ImGuiKey_F5, false))
            _reload.request();
        if (shortcut && ImGui::IsKeyPressed(ImGuiKey_F6, false))
            _reload.watch = !_reload.watch;

        const bool failed = _reload.failed;
        EX_TRY(_reload.update(glfwGetTime(), [this](const auto& path, const auto& changed) -> Result<size_t>
        {
            if (reloadNeedsWait(changed))
                EX_TRY(waitForFrames());
            const auto before = _pipelineCache.stats();
            auto result = _pipelines.reload(path, changed, gpuLifetime());
            if (result && !changed.empty())
                shadersReloaded(changed, before);
            return result;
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

    bool VulkanSampleApp::inspectingBuffers() const
    {
        return _runtime->buffers.open;
    }

    bool VulkanSampleApp::inspectingImage(std::string_view name) const
    {
        return _runtime->inspector.open && _runtime->inspector.selected.name == name;
    }

    Status VulkanSampleApp::inspectFrame(VkCommandBuffer cmd)
    {
        auto& tools = *_runtime;
        if (_passes.recording() || tools.inspector.requested() || tools.buffers.requested())
        {
            // A sample may rebuild its targets during render. Resolve the name against the new objects.
            ResourceCatalog list;
            resources(list);
            if (_passes.recording())
                EX_TRY(_passes.finish(cmd, list));
            if (tools.buffers.requested())
            {
                tools.buffers.record(list, _passes.calls.frame(), _pipelineCache.catalog, _vk.device,
                                     _vk.memory, cmd, _frameIndex, tools.capture.frame());
                if (!tools.draws.open && !tools.history.recording())
                    _passes.calls = {};
            }
            if (tools.history.recording())
                tools.history.finish(_vk.device, list, _passes.calls, tools.draws.open);
            if (tools.inspector.requested())
                tools.inspector.record(list, _vk.device, _vk.physicalDevice, _vk.memory, cmd, _frameIndex);
        }
        return {};
    }

    bool VulkanSampleApp::inspectorsEnabled() const
    {
        return _ui.visible && !_runtime->benchmark && !_visualTest && !_runtime->renderDoc.automated();
    }

    Status VulkanSampleApp::updateUi(const FrameContext& frame)
    {
        return _ui.update(
            [this, frame]() -> Status
            {
                auto& tools = *_runtime;
                const bool ctrl = ImGui::GetIO().KeyCtrl;
                EX_TRY(cameraStatus(_cameraRecorder.beginFrame(ctrl && ImGui::IsKeyPressed(ImGuiKey_F9, false),
                                                              ctrl && ImGui::IsKeyPressed(ImGuiKey_F10, false))));
                EX_TRY(updateShaders());
                EX_TRY(controls());
                if (ImGui::GetIO().KeyCtrl)
                {
                    if (ImGui::IsKeyPressed(ImGuiKey_F8, false))
                        tools.renderDoc.request();
                    if (ImGui::IsKeyPressed(ImGuiKey_F12, false))
                        tools.capture.requestScreenshot();
                    if (ImGui::IsKeyPressed(ImGuiKey_F11, false) && !tools.capture.offline())
                    {
                        tools.capture.toggleVideo();
                        updateCaptureTitle();
                    }
                }
                tools.panel.draw(_timestamps.supported(), _queueDebug, _pipelineCache,
                                 reloadEnabled() && !_reload.bistro);
                if (inspectorsEnabled())
                {
                    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_F4, false))
                        _passes.open = !_passes.open;
                    _passes.draw(tools.inspector);
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_J, false))
                        tools.draws.open = !tools.draws.open;
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_G, false))
                    {
                        if (tools.buffers.open)
                            tools.buffers.open = false;
                        else
                            tools.buffers.select();
                    }
                    tools.draws.draw(_passes.calls, tools.capture.frame(), _pipelineCache.catalog, tools.pipelines, tools.inspector, tools.buffers);
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_P, false))
                        tools.pipelines.open = !tools.pipelines.open;
                    tools.pipelines.draw(_pipelineCache);
                    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_F3, false))
                        tools.inspector.open = !tools.inspector.open;
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_M, false))
                        tools.memory.open = !tools.memory.open;
                    if (tools.inspector.open || tools.memory.open || tools.buffers.open)
                    {
                        ResourceCatalog list;
                        resources(list);
                        if (tools.memory.open)
                            tools.memory.draw(_vk.device, _vk.physicalDevice, _vk.memory,
                                              _vk.enabled.memoryBudget, list, tools.inspector, tools.submission);
                        if (tools.inspector.open)
                            tools.inspector.draw(list, _vk.device, _vk.memory, _samplerCache,
                                                 tools.submission, frame.serial);
                        if (!tools.inspector.viewBuffer.empty())
                            tools.buffers.select(nullptr, std::exchange(tools.inspector.viewBuffer, {}));
                        tools.buffers.draw(list);
                        if (tools.buffers.needsTrace() && !tools.draws.open)
                            _passes.calls.start(tools.capture.frame());
                    }
                    if (!tools.inspector.viewHistory.empty())
                        tools.history.select(std::exchange(tools.inspector.viewHistory, {}));
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_H, false))
                    {
                        if (tools.history.open)
                            tools.history.open = false;
                        else
                            tools.history.select(tools.inspector.open ? tools.inspector.selected.name : std::string{});
                    }
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_N, false))
                    {
                        if (tools.history.graph.open)
                            tools.history.graph.open = false;
                        else
                            tools.history.graph.select();
                    }
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Y, false))
                    {
                        if (tools.history.sync.open)
                            tools.history.sync.open = false;
                        else
                            tools.history.sync.select();
                    }
                    if (ctrl && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_L, false))
                    {
                        if (tools.history.lifetimes.open)
                            tools.history.lifetimes.open = false;
                        else
                            tools.history.lifetimes.select();
                    }
                    tools.history.draw(tools.inspector, tools.draws);
                    if (tools.history.recording() && !_passes.calls.recording())
                        _passes.calls.start(tools.capture.frame());
                    EX_TRY(_passes.start(_vk, frameCount(), frame.commands, frame.slot,
                                         tools.capture.frame()));
                }
                return {};
            });
    }

    void VulkanSampleApp::updateCaptureTitle(int64_t capturedFrame)
    {
        std::string title = _runtime->capture.recording() ? "[REC] " : "";
        if (_cameraRecorder.active())
            title += _cameraRecorder.playing() ? "[Camera PLAY] " : "[Camera REC] ";
        if (capturedFrame >= 0)
            title += std::format("[RenderDoc saved frame {}] ", capturedFrame);
        title += _config.window.title;
        glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
    }

    Status VulkanSampleApp::cameraStatus(Status status)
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

    Status VulkanSampleApp::checkRenderDoc(Status status)
    {
        if (status || _runtime->renderDoc.automated())
            return status;

        std::fprintf(stderr, "RenderDoc: %s\n", status.error().message.c_str());
        const auto title = "[RenderDoc unavailable - see console] " + _config.window.title;
        glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
        return {};
    }

    Status VulkanSampleApp::checkCapture(Status status)
    {
        if (status || _runtime->capture.automated() || status.error().result != VK_SUCCESS)
            return status;

        // An interactive file or codec error must not terminate the sample.
        _runtime->capture.cancel();
        std::fprintf(stderr, "Capture stopped: %s\n", status.error().message.c_str());
        const auto title = "[Capture failed - see console] " + _config.window.title;
        glfwSetWindowTitle(_window.GetGLFWWindow(), title.c_str());
        return {};
    }
} // namespace Eugenix::Vulkan
