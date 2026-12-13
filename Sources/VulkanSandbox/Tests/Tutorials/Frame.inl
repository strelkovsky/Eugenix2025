virtual Result<> prepare() = 0;
virtual Result<> render() = 0;
virtual Result<> controls() = 0;
virtual Result<> resize() = 0;

Result<> createPresentation(bool) final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    ImGui_ImplVulkan_InitInfo ui{};
    ui.ApiVersion = VK_API_VERSION_1_3;
    ui.Instance = _instance;
    ui.PhysicalDevice = _physicalDevice;
    ui.Device = _device;
    ui.QueueFamily = *_queueFamilyIndices.graphics;
    ui.Queue = _graphicsQueue;
    ui.MinImageCount = 2;
    ui.ImageCount = _swapchain.ImageCount();
    ui.DescriptorPoolSize = 32;
    ui.UseDynamicRendering = true;
    ui.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    ui.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ui.PipelineRenderingCreateInfo.pColorAttachmentFormats = &screen.format;
    vulkanUI = ImGui_ImplVulkan_Init(&ui);
    if (!vulkanUI)
        return fail(ErrorKind::Initialization, "ImGui Vulkan initialization failed");
    return resize();
}

void releasePresentation() final
{
    if (vulkanUI)
        ImGui_ImplVulkan_Shutdown();
    vulkanUI = false;
}

Result<> initializeResources() final
{
    extent = _swapchain.Extent();
    screen.format = _swapchain.ImageFormat();
    screen.extent = extent;
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    glfwUI = ImGui_ImplGlfw_InitForVulkan(_window.GetGLFWWindow(), true);
    if (!glfwUI)
        return fail(ErrorKind::Initialization, "ImGui GLFW initialization failed");
    EX_TRY(createBindings());
    return prepare();
}

Result<> recordFrame(const FrameContext& frame, uint32_t index) final
{
    cmd = frame.commands;
    if (submitted)
        staging.clear();
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[index], _swapchain.ImageViews()[index]));
    EX_TRY(checkResult(vkResetDescriptorPool(_device, descriptors, 0), "vkResetDescriptorPool"));
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    EX_TRY(controls());
    ImGui::Render();
    EX_TRY(render());
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    begin({&screen}, nullptr, true);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    submitted = true;
    return {};
}

void releaseResources() final
{
    if (glfwUI)
        ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    vkDestroyDescriptorPool(_device, descriptors, nullptr);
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
    staging.clear();
    images.clear();
    targetBuffers.clear();
    buffers.clear();
}
