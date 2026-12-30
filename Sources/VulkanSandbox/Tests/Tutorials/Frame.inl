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

void releasePresentation() final
{
    screen.detachSwapchainImage();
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

Result<> recordFrame(const FrameContext& frame) final
{
    cmd = frame.commands;
    firstDispatch = true;
    debugCursor = 0;
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[frame.imageIndex], _swapchain.ImageViews()[frame.imageIndex]));
    drawUniforms[frame.slot].reset();
    if (heaps)
        heaps->begin(cmd, frame.slot);
    else
    {
        descriptorCache.reset();
        EX_TRY(checkResult(vkResetDescriptorPool(_vk.device, descriptorPools[frame.slot], 0),
                           "vkResetDescriptorPool"));
    }
    EX_TRY(updateUi(frame));
    EX_TRY(render());
    if (_maxGpuCheckpoints)
        EX_TRY(gpuCheckpoint(cmd)); // Separate the final scene pass from the UI and present transition.
    _stats.dynamicUniforms = drawUniforms[frame.slot].stats();
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    _debug.pass(cmd, "ImGui and presentation");
    beginRendering(std::array{&screen}, nullptr, true, nullptr, 0, false, "ImGui and presentation");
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
        vkDestroyDescriptorPool(_vk.device, pool, nullptr);
    for (auto& [key, p] : pipelines)
        _pipelineCache.release(p);
    for (auto& [key, p] : kernels)
        _pipelineCache.release(p);
    releaseSample();
    textureTable.destroy(_vk.device);
    heaps.reset();
    vkDestroyPipelineLayout(_vk.device, layout, nullptr);
    vkDestroyDescriptorSetLayout(_vk.device, bindings, nullptr);
    vkDestroySampler(_vk.device, anisotropicSampler, nullptr);
    vkDestroySampler(_vk.device, repeatSampler, nullptr);
    vkDestroySampler(_vk.device, panoramaSampler, nullptr);
    vkDestroySampler(_vk.device, sampler, nullptr);
    vkDestroySampler(_vk.device, nearestSampler, nullptr);
    vkDestroySampler(_vk.device, nearestRepeatSampler, nullptr);
    vkDestroySampler(_vk.device, compareSampler, nullptr);
    images.clear();
    targetBuffers.clear();
    drawUniforms.clear();
    buffers.clear();
}
