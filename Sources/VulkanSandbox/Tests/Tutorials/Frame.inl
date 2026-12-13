virtual void prepare() = 0;
virtual void render() = 0;
virtual void controls() = 0;
virtual void resize() = 0;
int frameLimit{};
int frameNumber{};

void initPresentation()
{
    extent = _swapchain.Extent();
    finished.resize(_swapchain.ImageCount());
    for (auto& semaphore : finished)
        semaphore = CreateSemaphore(_device, nullptr);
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
        throw std::runtime_error("ImGui Vulkan initialization failed");
}

void releasePresentation()
{
    if (vulkanUI)
        ImGui_ImplVulkan_Shutdown();
    vulkanUI = false;
    for (auto s : finished)
        vkDestroySemaphore(_device, s, nullptr);
    finished.clear();
}

bool onInit() final
{
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    glfwUI = ImGui_ImplGlfw_InitForVulkan(_window.GetGLFWWindow(), true);
    if (!glfwUI)
        return false;
    initPresentation();
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    ci.queueFamilyIndex = *_queueFamilyIndices.graphics;
    check(vkCreateCommandPool(_device, &ci, nullptr, &pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(_device, &ai, &cmd));
    available = CreateSemaphore(_device, nullptr);
    fence = CreateFence(_device, nullptr, VK_FENCE_CREATE_SIGNALED_BIT);
    createBindings();
    prepare();
    resize();
    return true;
}

void rebuild()
{
    check(vkDeviceWaitIdle(_device));
    releasePresentation();
    _swapchain.Destroy(_device, _allocator);
    if (!_swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices, _allocator))
        throw std::runtime_error("Swapchain recreation failed");
    initPresentation();
    resize();
    _window.ResetResizeFlag();
}

void onRender() final
{
    if (!_window.GetWidth() || !_window.GetHeight())
    {
        glfwWaitEvents();
        return;
    }
    if (_window.WasResized())
        rebuild();
    // One frame owns the mutable lesson data. Presentation semaphores belong to images.
    check(vkWaitForFences(_device, 1, &fence, VK_TRUE, UINT64_MAX));
    if (frameNumber)
        staging.clear();
    uint32_t index{};
    auto acquire =
        vkAcquireNextImageKHR(_device, _swapchain.MativeHandle(), UINT64_MAX, available, {}, &index);
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR)
    {
        rebuild();
        return;
    }
    if (acquire != VK_SUBOPTIMAL_KHR)
        check(acquire);
    screen.attachSwapchainImage(_swapchain.Images()[index], _swapchain.ImageViews()[index]);
    check(vkResetCommandPool(_device, pool, 0));
    check(vkResetDescriptorPool(_device, descriptors, 0));
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    controls();
    ImGui::Render();
    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd, &beginInfo));
    render();
    uniforms->write(&scene, sizeof(scene));
    begin({&screen}, nullptr, true);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    check(vkEndCommandBuffer(cmd));
    VkCommandBufferSubmitInfo command{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    command.commandBuffer = cmd;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = available;
    wait.stageMask = allStages;
    VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signal.semaphore = finished[index];
    signal.stageMask = allStages;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.waitSemaphoreInfoCount = submit.commandBufferInfoCount = submit.signalSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &wait;
    submit.pCommandBufferInfos = &command;
    submit.pSignalSemaphoreInfos = &signal;
    check(vkResetFences(_device, 1, &fence));
    check(vkQueueSubmit2(_graphicsQueue, 1, &submit, fence));
    auto result = _swapchain.Present(_device, _presentQueue, {finished[index]}, index);
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
        rebuild();
    else
        check(result);
    ++frameNumber;
    if (frameLimit > 0 && frameNumber >= frameLimit)
        glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
}

void onCleanup() final
{
    releasePresentation();
    if (glfwUI)
        ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    vkDestroyFence(_device, fence, nullptr);
    vkDestroySemaphore(_device, available, nullptr);
    vkDestroyCommandPool(_device, pool, nullptr);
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
