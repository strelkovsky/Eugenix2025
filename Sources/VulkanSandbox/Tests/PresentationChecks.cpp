#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Presentation.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<Swapchain>);
static_assert(!std::is_copy_constructible_v<Presentation>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Presentation check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    struct Probe final : Presentation::Client
    {
        explicit Probe(const Swapchain& target) : chain(target) {}

        Result<> attachPresentation(bool formatChanged) override
        {
            valid &= !active && chain.NativeHandle() && chain.ImageCount() &&
                     chain.ImageViews().size() == chain.ImageCount() && chain.Extent().width && chain.Extent().height;
            for (auto view : chain.ImageViews())
                valid &= view != VK_NULL_HANDLE;
            active = chain.NativeHandle();
            changed = formatChanged;
            ++attached;
            if (reject)
                return fail(ErrorKind::Initialization, "Intentional presentation failure");
            return {};
        }

        void detachPresentation() override
        {
            valid &= active && active == chain.NativeHandle() && !chain.ImageViews().empty();
            active = {};
            ++detached;
        }

        const Swapchain& chain;
        VkSwapchainKHR active{};
        unsigned attached{}, detached{};
        bool changed{}, reject{}, valid{true};
    };

    bool checkPresentation(Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.forcedPresentMode = VK_PRESENT_MODE_FIFO_KHR;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        const auto& vk = context.info();

        Presentation session;
        const auto& chain = session.swapchain();
        Probe probe(chain);
        CHECK(!session.prepare() && !session.attach(probe) && !session.requestRebuild());
        CHECK(session.initialize(vk, window, true));
        CHECK(!session.initialize(vk, window, true));
        CHECK(chain.PresentMode() == VK_PRESENT_MODE_FIFO_KHR);
        CHECK(session.attach(probe) && !session.attach(probe));
        CHECK(probe.changed && probe.valid);
        CHECK(!session.requestRebuild() && probe.active);
        session.shutdown();
        session.shutdown();
        CHECK(probe.valid && probe.detached == 1 && !chain.NativeHandle() && !chain.ImageCount());
        CHECK(chain.ImageViews().empty() && !chain.Extent().width && chain.ImageFormat() == VK_FORMAT_UNDEFINED);

        CHECK(session.initialize(vk, window, false));
        CHECK(session.attach(probe) && probe.changed);
        CHECK(session.prepare().value_or(false));
        // Two surface notifications and multiple window events must result in one replacement.
        CHECK(session.requestRebuild() && session.requestRebuild());
        auto* handle = window.GetGLFWWindow();
        glfwSetWindowSize(handle, 420, 270);
        glfwSetWindowSize(handle, 480, 320);
        window.Update();
        CHECK(window.WasResized());
        auto ready = session.prepare();
        CHECK(ready && !*ready && !window.WasResized());
        CHECK(probe.valid && probe.attached == 3 && probe.detached == 2 && !probe.changed);
        CHECK(chain.Extent().width == window.GetWidth() && chain.Extent().height == window.GetHeight());
        CHECK(session.prepare().value_or(false) && probe.attached == 3);

        // A WSI status alone must also trigger replacement, even at the same extent.
        CHECK(session.requestRebuild());
        ready = session.prepare();
        CHECK(ready && !*ready && probe.valid && !probe.changed && probe.attached == 4);
        probe.reject = true;
        CHECK(session.requestRebuild() && !session.prepare());
        CHECK(!probe.active && probe.valid && probe.attached == 5 && probe.detached == 5);
        probe.reject = false;
        CHECK(session.attach(probe) && probe.changed);

#ifdef _WIN32
        // Queue the restore/close message so the wait loop must dispatch it before returning.
        const auto hwnd = glfwGetWin32Window(handle);
        glfwIconifyWindow(handle);
        CHECK(glfwGetWindowAttrib(handle, GLFW_ICONIFIED));
        CHECK(PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0));
        ready = session.prepare();
        CHECK(ready && !*ready && !glfwGetWindowAttrib(handle, GLFW_ICONIFIED));
        CHECK(probe.active && probe.valid && session.prepare().value_or(false));
        glfwIconifyWindow(handle);
        CHECK(glfwGetWindowAttrib(handle, GLFW_ICONIFIED));
        CHECK(PostMessageW(hwnd, WM_CLOSE, 0, 0));
        ready = session.prepare();
        CHECK(ready && !*ready && window.ShouldClose() && !probe.active);
#endif

        session.shutdown();
        CHECK(probe.valid && probe.attached == probe.detached);
        std::printf("Presentation | %u balanced attachments | resize, recovery and shutdown verified\n", probe.attached);
        return true;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Presentation checks", 320, 240, true}))
        return 1;
    const bool success = checkPresentation(window);
    window.Shutdown();
    return success ? 0 : 1;
}
