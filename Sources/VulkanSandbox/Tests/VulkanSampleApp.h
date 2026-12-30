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

#include "Render/Vulkan/UploadBatch.h"
#include "Render/Vulkan/CommandState.h"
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

        Result<> configureCamera(const Capture::CameraOptions& options, std::string_view key, unsigned fps);
        void configureBenchmark(const Benchmark::Options& options, unsigned fps);
        void configureVisualTest(unsigned fps);
        void setFrameLimit(int count);

      protected:
        VulkanSampleApp(const AppConfig& config, uint32_t count);

        uint32_t frameCount() const
        {
            return static_cast<uint32_t>(_frames.size());
        }

        // Called before resetting the current fence, only for edits to shared GPU state.
        Result<> waitForFrames() const;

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

        bool renderDocReady() const;

        void markPass(VkCommandBuffer cmd, const char* label)
        {
            deviceFault().mark(cmd, label);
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

        Result<> attachUi(VkRenderPass pass);

        ShaderReload _reload;
        virtual Result<size_t> applyShaders(const fs::path& directory, const std::set<std::string>& changed) = 0;
        bool reloadEnabled() const;

        Result<> updateShaders();

        virtual void showShaderError() {}

        // A draw preview can request any indirect buffer after the last graph pass.
        bool inspectingBuffers() const;
        bool inspectingImage(std::string_view name) const;

        virtual void resources(ResourceCatalog&) {}

        void inspectFrame(VkCommandBuffer cmd);
        bool inspectorsEnabled() const;

        Result<> updateUi();

        Result<> queueUpload(Texture* target, const void* data, size_t bytes);
        Result<> queueGeometry(Buffer& target, const void* data);

      private:
        struct Runtime;
        std::unique_ptr<Runtime> _runtime;

        virtual Result<> controls() { return {}; }

        virtual Result<> initializeResources() = 0;
        virtual Result<> createPresentation(bool formatChanged) = 0;
        virtual void releasePresentation() {}
        virtual Result<> recordFrame(const FrameContext& frame, uint32_t imageIndex) = 0;
        virtual void releaseResources() = 0;

        VkCommandPool _commandPool{};
        UploadBatch _uploads;
        GpuTimestamps _timestamps;
        CommandState _commandState;
        int _frameLimit{};
        bool _firstPresent = true;
        bool _cameraActive{};
        std::deque<FrameContext> _frames;
        // Presentation can outlive the graphics fence. Reuse this semaphore by acquired image.
        std::vector<VkSemaphore> _renderFinished;

        Result<> onInit() final;
        Result<> onRender() final;
        Result<> onCleanup(bool idle) final;

        Result<> initPresentation(bool formatChanged);
        void destroyPresentation();
        Result<> recreateSwapchain();

        Result<> resolveFrame();
        Result<> submitFrame(const FrameContext& frame, VkSemaphore finished);
        Result<> finishBenchmark();

        void updateCaptureTitle(int64_t capturedFrame = -1);
        Result<> cameraStatus(Result<> status);
        Result<> checkRenderDoc(Result<> status);
        Result<> checkCapture(Result<> status);
    };
} // namespace Eugenix::Vulkan
