virtual Status prepare() = 0;
virtual Status render() = 0;
virtual Status resize() = 0;

Status createPresentation(bool) final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    EX_TRY(attachUi(VK_NULL_HANDLE));
    return resize();
}

void releasePresentation() final
{
    screen.detachSwapchainImage();
}

Status initializeResources() final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    drawUniforms.resize(frameCount());
    EX_TRY(createBindings());
    return prepare();
}

Status recordFrame(const FrameContext& frame) final
{
    cmd = frame.commands;
    resourceStates.beginFrame(imageBarriers, batchBarriers);
    debugCursor = 0;
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[frame.imageIndex], _swapchain.ImageViews()[frame.imageIndex]));
    drawUniforms[frame.slot].reset();
    EX_TRY(resourceBindings().begin(frame.slot));
    EX_TRY(updateUi(frame));
    EX_TRY(render());
    if (_maxGpuCheckpoints)
        EX_TRY(gpuCheckpoint(cmd)); // Separate the final scene pass from the UI and present transition.
    _stats.dynamicUniforms = drawUniforms[frame.slot].stats();
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    ProfilingEncoder(cmd).pass(_debug, "ImGui and presentation");
    EX_TRY(beginRendering({.colors = std::array{&screen}, .load = true},
                          AttachmentTransitions::Immediate, {}, "ImGui and presentation"));
    _ui.draw(cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    EX_TRY(inspectFrame(cmd));
    for (auto [current, next] : frameBuffers)
        current->swap(*next);
    return {};
}

virtual void releaseSample() {}

void releaseResources() final
{
    _pipelines.clear();
    releaseSample();
    textureTable.destroy(_vk.device);
    heaps.reset();
    drawBindings.reset();
    samplers = {};
    images.clear();
    targetBuffers.clear();
    drawUniforms.clear();
    buffers.clear();
}
