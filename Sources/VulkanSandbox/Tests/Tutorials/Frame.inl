virtual Result<> prepare() = 0;
virtual Result<> render() = 0;
virtual Result<> resize() = 0;

Result<> createPresentation(bool) final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    EX_TRY(attachUi(VK_NULL_HANDLE));
    return resize();
}

Result<> initializeResources() final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    drawUniforms.resize(frameCount());
    EX_TRY(createBindings());
    return prepare();
}

Result<> recordFrame(const FrameContext& frame, uint32_t index) final
{
    cmd = frame.commands;
    firstDispatch = true;
    debugCursor = 0;
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[index], _swapchain.ImageViews()[index]));
    drawUniforms[_frameIndex].reset();
    if (heaps)
        heaps->begin(cmd, _frameIndex);
    else
    {
        descriptorCache.reset();
        EX_TRY(checkResult(vkResetDescriptorPool(_device, descriptorPools[_frameIndex], 0),
                           "vkResetDescriptorPool"));
    }
    EX_TRY(updateUi());
    EX_TRY(render());
    if (_maxGpuCheckpoints)
        EX_TRY(gpuCheckpoint(cmd)); // Separate the final scene pass from the UI and present transition.
    _stats.dynamicUniforms = drawUniforms[_frameIndex].stats();
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    _debug.pass(cmd, "ImGui and presentation");
    beginRendering({&screen}, nullptr, true, nullptr, 0, false, "ImGui and presentation");
    _ui.draw(cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    inspectFrame(cmd);
    for (auto [current, next] : frameBuffers)
        current->swap(*next);
    return {};
}

virtual void releaseSample() {}

void releaseResources() final
{
    for (auto pool : descriptorPools)
        vkDestroyDescriptorPool(_device, pool, nullptr);
    for (auto& [key, p] : pipelines)
        vkDestroyPipeline(_device, p, nullptr);
    for (auto& [key, p] : kernels)
        vkDestroyPipeline(_device, p, nullptr);
    releaseSample();
    textureTable.destroy(_device);
    heaps.reset();
    vkDestroyPipelineLayout(_device, layout, nullptr);
    vkDestroyDescriptorSetLayout(_device, bindings, nullptr);
    vkDestroySampler(_device, anisotropicSampler, nullptr);
    vkDestroySampler(_device, repeatSampler, nullptr);
    vkDestroySampler(_device, panoramaSampler, nullptr);
    vkDestroySampler(_device, sampler, nullptr);
    vkDestroySampler(_device, nearestSampler, nullptr);
    vkDestroySampler(_device, nearestRepeatSampler, nullptr);
    vkDestroySampler(_device, compareSampler, nullptr);
    images.clear();
    targetBuffers.clear();
    drawUniforms.clear();
    buffers.clear();
}
