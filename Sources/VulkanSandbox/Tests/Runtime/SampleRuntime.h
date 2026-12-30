#pragma once

#include "../VulkanSampleApp.h"
#include "Render/Vulkan/FrameSubmission.h"
#include "../MemoryInspector.h"
#include "../ResourceHistoryPanel.h"
#include "../RenderStatsPanel.h"
#include "../Benchmark/Recorder.h"
#include "Render/Capture/FrameCapture.h"
#include "Render/Capture/RenderDoc.h"

namespace Eugenix::Vulkan
{
    // Owned by one sample. Keep the inspector and capture implementations
    // out of every translation unit that derives from VulkanSampleApp.
    struct VulkanSampleApp::Runtime
    {
        FrameSubmission submission;
        std::vector<std::optional<RenderStats>> submitted;

        ResourceInspector inspector;
        MemoryInspector memory;
        PipelineInspector pipelines;
        DrawInspector draws;
        BufferView::Viewer buffers;
        ResourceHistoryPanel history;

        RenderStatsPanel panel;
        Capture::FrameCapture capture;
        Capture::RenderDoc renderDoc;
        std::optional<Benchmark::Recorder> benchmark;
    };
} // namespace Eugenix::Vulkan
