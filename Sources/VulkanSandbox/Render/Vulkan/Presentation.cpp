#include "Presentation.h"

#include "App/Window.h"
#include "DeviceInfo.h"

namespace Eugenix::Vulkan
{
    Result<> Presentation::initialize(const VulkanDeviceInfo& vk, Window& window, bool automated)
    {
        if (_vk || !vk.device || !window.GetGLFWWindow())
            return fail(ErrorKind::InvalidState, "Invalid presentation initialization");

        _vk = &vk;
        _window = &window;
        _automated = automated;
        auto status = replace();
        if (!status)
            shutdown();
        return status;
    }

    Result<> Presentation::attach(Client& client)
    {
        if (!_swapchain.NativeHandle() || _client)
            return fail(ErrorKind::InvalidState, "Invalid presentation client");

        _client = &client;
        return connect(true);
    }

    Result<> Presentation::connect(bool formatChanged)
    {
        auto status = _client->attachPresentation(formatChanged);
        if (!status)
            detach(); // Also release partially constructed framebuffers and UI resources.
        return status;
    }

    void Presentation::detach()
    {
        if (_client)
            _client->detachPresentation();
        _client = nullptr;
    }

    void Presentation::shutdown()
    {
        detach();
        _swapchain.reset();
        _vk = nullptr;
        _window = nullptr;
        _automated = false;
        _pending = false;
    }

    Result<> Presentation::requestRebuild()
    {
        if (!_vk)
            return fail(ErrorKind::InvalidState, "Missing presentation device");
        if (_automated)
            return fail(ErrorKind::InvalidState, "Swapchain changed during automated capture");
        _pending = true;
        return {};
    }

    Result<bool> Presentation::prepare()
    {
        if (!_window || !_swapchain.NativeHandle())
            return fail(ErrorKind::InvalidState, "Missing swapchain");
        if (_window->ShouldClose())
            return false;
        if (_window->WasResized() || glfwGetWindowAttrib(_window->GetGLFWWindow(), GLFW_ICONIFIED))
            EX_TRY(requestRebuild());
        if (!_pending)
            return true;

        // A graphics fence alone does not cover the presentation queue.
        EX_TRY(checkResult(vkDeviceWaitIdle(_vk->device), "vkDeviceWaitIdle"));
        const auto format = _swapchain.ImageFormat();
        auto* client = _client;
        detach();
        EX_TRY(replace());
        if (client && !_window->ShouldClose())
        {
            _client = client;
            EX_TRY(connect(format != _swapchain.ImageFormat()));
        }
        return false;
    }

    Result<> Presentation::replace()
    {
        auto* handle = _window->GetGLFWWindow();
        while (!_window->ShouldClose())
        {
            int width{}, height{};
            glfwGetFramebufferSize(handle, &width, &height);
            if (width <= 0 || height <= 0 || glfwGetWindowAttrib(handle, GLFW_ICONIFIED))
            {
                if (_automated)
                    return fail(ErrorKind::InvalidState, "No drawable framebuffer for automated capture");
                glfwWaitEvents();
                continue;
            }

            _window->ResetResizeFlag();
            auto status = _swapchain.replace(*_vk, {static_cast<uint32_t>(width), static_cast<uint32_t>(height)});
            if (status)
            {
                _pending = false;
                return {};
            }
            if (_automated || status.error().result != VK_ERROR_OUT_OF_DATE_KHR)
                return status;

            // The surface can change between the size query and vkCreateSwapchainKHR.
            glfwWaitEventsTimeout(0.05);
        }
        return {};
    }
} // namespace Eugenix::Vulkan
