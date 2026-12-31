#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Render/Vulkan/FrameContext.h"
#include "Render/Vulkan/GpuLifetime.h"
#include "Render/Vulkan/Sampler.h"
#include "Runtime/CommandEncoder.h"
#include "App/SandboxApp.h"
#include "Render/Vulkan/GpuTimestamps.h"
#include "Render/Capture/Options.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Capture/CameraRecorder.h"
#include "ImGuiLayer.h"
#include "ShaderReload.h"
#include "ResourceInspector.h"
#include "ResourceSelection.h"
#include "PassInspector.h"
#include "RenderStats.h"
#include "Engine/Render/QueueDebug.h"
#include "Benchmark/Options.h"

namespace Eugenix::Vulkan
{
    class VulkanSampleApp : public SandboxApp, private Presentation::Client
    {
      public:
        ~VulkanSampleApp() override;

        // Configure before Run(), while no Vulkan handles have been allocated.
        void useSingleFrame();

        const VulkanConfig& requestedVulkan() const { return _config.vulkan; }

        void inspect(ResourceSelection selection);
        void showMemory();
        void showPasses();
        void showPipelines();
        void showDraws();
        void showBuffers();
        void showHistory(std::string name);
        void showLifetimes(std::string name);
        void showGraph(std::string name);
        void showSync(std::string name, bool pairs);
        void hideUi() { _ui.visible = false; }
        void disableInstancing();

        void configureCapture(const Capture::Options& options, std::string_view key,
                              Capture::RenderDocOptions renderDoc = {});

        Status configureCamera(const Capture::CameraOptions& options, std::string_view key, unsigned fps);
        void configureBenchmark(const Benchmark::Options& options, unsigned fps);
        void configureVisualTest(unsigned fps);
        void setFrameLimit(int count);

      protected:
        VulkanSampleApp(const AppConfig& config, uint32_t count);

        uint32_t frameCount() const
        {
            return _frameCount;
        }

        // Called before resetting the current fence, only for edits to shared GPU state.
        Status waitForFrames() const;
        GpuLifetime& gpuLifetime();

        // Timings belong to this completed submission, including its optional GPU query.
        virtual void onFrameComplete(RenderStats&, std::span<const double>) {}

        // Set before Run() to reserve additional timestamps per frame in flight.
        uint32_t _maxGpuCheckpoints{};

        Status gpuCheckpoint(VkCommandBuffer cmd)
        {
            return _timestamps.checkpoint(cmd, _frameIndex);
        }

        uint32_t _frameIndex{};
        RenderStats _stats;
        bool _visualTest{};
        Render::QueueDebug _queueDebug;
        ImGuiLayer _ui;
        PassInspector _passes;
        using SampleEncoder = CommandEncoder<PassInspector>;
        SampleEncoder _encoder{_stats, _passes, _pipelineCache.catalog};
        Capture::CameraRecorder _cameraRecorder;

        DebugUtils _debug;

        bool renderDocReady() const;

        void markPass(VkCommandBuffer cmd, const char* label)
        {
            deviceFault().mark(cmd, label);
            ProfilingEncoder(cmd).pass(_debug, label);
        }

        Status attachUi(VkRenderPass pass);

        ShaderReload _reload;
        SamplerCache _samplerCache;
        PipelineLibrary _pipelines{_vk, _pipelineCache, _debug, _reload};
        // A callback that overwrites shared resources may still need a host wait.
        virtual bool reloadNeedsWait(const std::set<std::string>&) const { return false; }
        virtual void shadersReloaded(const std::set<std::string>&, const PipelineStats&) {}
        bool reloadEnabled() const;

        Status updateShaders();

        virtual void showShaderError() {}

        // A draw preview can request any indirect buffer after the last graph pass.
        bool inspectingBuffers() const;
        bool inspectingImage(std::string_view name) const;

        virtual void resources(ResourceCatalog&) {}

        Status inspectFrame(VkCommandBuffer cmd);
        bool inspectorsEnabled() const;

        Status updateUi(const FrameContext& frame);

        Status queueUpload(Texture* target, const void* data, size_t bytes);
        Status queueGeometry(Buffer& target, const void* data);

      private:
        struct Runtime;
        std::unique_ptr<Runtime> _runtime;

        virtual Status controls() { return {}; }

        virtual Status initializeResources() = 0;
        virtual Status createPresentation(bool formatChanged) = 0;
        virtual void releasePresentation() {}
        virtual Status recordFrame(const FrameContext& frame) = 0;
        virtual void releaseResources() = 0;

        uint32_t _frameCount;
        GpuTimestamps _timestamps;
        int _frameLimit{};
        bool _firstPresent = true;
        bool _cameraActive{};

        Status onInit() final;
        Status onRender() final;
        Status onCleanup(bool idle) final;

        Status attachPresentation(bool formatChanged) final;
        void detachPresentation() final;

        Status resolveFrame();
        Status finishBenchmark();

        void updateCaptureTitle(int64_t capturedFrame = -1);
        Status cameraStatus(Status status);
        Status checkRenderDoc(Status status);
        Status checkCapture(Status status);
    };
} // namespace Eugenix::Vulkan
