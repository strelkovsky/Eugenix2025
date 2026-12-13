virtual Result<> prepare() = 0;
virtual Result<> render() = 0;
virtual Result<> controls() = 0;
virtual Result<> resize() = 0;

Result<> createPresentation(bool) final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    EX_TRY(ui.attach(_instance, _physicalDevice, _device, *_queueFamilyIndices.graphics, _graphicsQueue,
                     screen.format, _swapchain.ImageCount()));
    return resize();
}

void releasePresentation() final
{
    ui.detach();
}

Result<> initializeResources() final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    EX_TRY(ui.initialize(_window.GetGLFWWindow()));
    EX_TRY(createBindings());
    return prepare();
}

Result<> recordFrame(const FrameContext& frame, uint32_t index) final
{
    cmd = frame.commands;
    firstDispatch = true;
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[index], _swapchain.ImageViews()[index]));
    EX_TRY(checkResult(vkResetDescriptorPool(_device, descriptorPools[_frameIndex], 0),
                       "vkResetDescriptorPool"));
    EX_TRY(ui.update([this] { return controls(); }));
    EX_TRY(render());
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    begin({&screen}, nullptr, true);
    ui.draw(cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    for (auto [current, next] : frameBuffers)
        current->swap(*next);
    return {};
}

void releaseResources() final
{
    ui.shutdown();
    for (auto pool : descriptorPools)
        vkDestroyDescriptorPool(_device, pool, nullptr);
    for (auto& [key, p] : pipelines)
        vkDestroyPipeline(_device, p, nullptr);
    for (auto& [key, p] : kernels)
        vkDestroyPipeline(_device, p, nullptr);
    vkDestroyPipelineLayout(_device, layout, nullptr);
    vkDestroyDescriptorSetLayout(_device, bindings, nullptr);
    vkDestroySampler(_device, repeatSampler, nullptr);
    vkDestroySampler(_device, panoramaSampler, nullptr);
    vkDestroySampler(_device, sampler, nullptr);
    vkDestroySampler(_device, nearestSampler, nullptr);
    vkDestroySampler(_device, nearestRepeatSampler, nullptr);
    vkDestroySampler(_device, compareSampler, nullptr);
    images.clear();
    targetBuffers.clear();
    buffers.clear();
}
