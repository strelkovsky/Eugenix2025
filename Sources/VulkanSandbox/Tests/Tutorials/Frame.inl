virtual Result<> prepare() = 0;
virtual Result<> render() = 0;
virtual Result<> controls() = 0;
virtual Result<> resize() = 0;
int frameLimit{};
int frameNumber{};

Result<> initPresentation()
{
    extent = _swapchain.Extent();
    finished.resize(_swapchain.ImageCount());
    for (auto& semaphore : finished)
        EX_ASSIGN(semaphore, CreateSemaphore(_device, nullptr));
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
    return {};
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

Result<> onInit() final
{
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    glfwUI = ImGui_ImplGlfw_InitForVulkan(_window.GetGLFWWindow(), true);
    if (!glfwUI)
        return fail(ErrorKind::Initialization, "ImGui GLFW initialization failed");
    EX_TRY(initPresentation());
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    ci.queueFamilyIndex = *_queueFamilyIndices.graphics;
    EX_TRY(checkResult(vkCreateCommandPool(_device, &ci, nullptr, &pool), "vkCreateCommandPool"));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.commandBufferCount = 1;
    EX_TRY(checkResult(vkAllocateCommandBuffers(_device, &ai, &cmd), "vkAllocateCommandBuffers"));
    EX_ASSIGN(available, CreateSemaphore(_device, nullptr));
    EX_ASSIGN(fence, CreateFence(_device, nullptr, VK_FENCE_CREATE_SIGNALED_BIT));
    EX_TRY(createBindings());
    EX_TRY(prepare());
    EX_TRY(resize());
    return {};
}

Result<> rebuild()
{
    EX_TRY(checkResult(vkDeviceWaitIdle(_device), "vkDeviceWaitIdle"));
    releasePresentation();
    _swapchain.Destroy(_device, _allocator);
    EX_TRY(_swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices, _allocator));
    EX_TRY(initPresentation());
    EX_TRY(resize());
    _window.ResetResizeFlag();
    return {};
}

Result<> onRender() final
{
    if (!_window.GetWidth() || !_window.GetHeight())
    {
        glfwWaitEvents();
        return {};
    }
    if (_window.WasResized())
        EX_TRY(rebuild());
    // One frame owns the mutable lesson data. Presentation semaphores belong to images.
    EX_TRY(checkResult(vkWaitForFences(_device, 1, &fence, VK_TRUE, UINT64_MAX), "vkWaitForFences"));
    if (frameNumber)
        staging.clear();
    uint32_t index{};
    auto acquire =
        vkAcquireNextImageKHR(_device, _swapchain.MativeHandle(), UINT64_MAX, available, {}, &index);
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR)
    {
        EX_TRY(rebuild());
        return {};
    }
    if (acquire != VK_SUBOPTIMAL_KHR)
        EX_TRY(checkResult(acquire, "vkAcquireNextImageKHR"));
    EX_TRY(screen.attachSwapchainImage(_swapchain.Images()[index], _swapchain.ImageViews()[index]));
    EX_TRY(checkResult(vkResetCommandPool(_device, pool, 0), "vkResetCommandPool"));
    EX_TRY(checkResult(vkResetDescriptorPool(_device, descriptors, 0), "vkResetDescriptorPool"));
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    EX_TRY(controls());
    ImGui::Render();
    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    EX_TRY(checkResult(vkBeginCommandBuffer(cmd, &beginInfo), "vkBeginCommandBuffer"));
    EX_TRY(render());
    EX_TRY(uniforms->write(&scene, sizeof(scene)));
    begin({&screen}, nullptr, true);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    end();
    screen.transition(cmd, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    EX_TRY(checkResult(vkEndCommandBuffer(cmd), "vkEndCommandBuffer"));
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
    EX_TRY(checkResult(vkResetFences(_device, 1, &fence), "vkResetFences"));
    EX_TRY(checkResult(vkQueueSubmit2(_graphicsQueue, 1, &submit, fence), "vkQueueSubmit2"));
    auto result = _swapchain.Present(_device, _presentQueue, {finished[index]}, index);
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
        EX_TRY(rebuild());
    else
        EX_TRY(checkResult(result, "vkQueuePresentKHR"));
    ++frameNumber;
    if (frameLimit > 0 && frameNumber >= frameLimit)
        glfwSetWindowShouldClose(_window.GetGLFWWindow(), true);
    return {};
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
