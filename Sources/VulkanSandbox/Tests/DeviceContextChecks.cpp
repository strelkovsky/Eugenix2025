#include "Render/Vulkan/Context.h"
#include "App/Window.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<VulkanDeviceContext>);
static_assert(!std::is_move_constructible_v<VulkanDeviceContext>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Context check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

static bool checkContext(const Eugenix::Window& window)
{
    VulkanDeviceContext context;
    const auto& vk = context.info();
    auto empty = [&]
    {
        return !vk.instance && !vk.surface && !vk.physicalDevice && !vk.device &&
               !vk.graphicsQueue && !vk.presentQueue && vk.queues.empty() && vk.extensions.empty() && vk.enabledExtensions.empty() &&
               vk.graphicsFamily == VK_QUEUE_FAMILY_IGNORED && vk.presentFamily == VK_QUEUE_FAMILY_IGNORED &&
               !vk.graphicsSupportsCompute();
    };

    CHECK(empty());
    // Rejected by the surface capability check, before submitting any invalid usage to Vulkan.
    VulkanConfig request;
    request.forcedImageUsage = ~VkImageUsageFlags{0};
    auto rejected = context.initialize(window, request, DeviceDiagnostics::Off);
    CHECK(!rejected && rejected.error().kind == ErrorKind::Unsupported);
    CHECK(empty());

    request.forcedImageUsage.reset();
    request.meshShader = request.taskShader = true;
    request.rayQuery = request.descriptorHeap = true;
    request.optionalSamplerAnisotropy = true;
    CHECK(context.initialize(window, request, DeviceDiagnostics::Off));
    CHECK(vk.instance && vk.surface && vk.physicalDevice && vk.device && vk.graphicsQueue && vk.presentQueue);
    CHECK(vk.graphicsFamily < vk.queues.size() && vk.presentFamily < vk.queues.size());
    CHECK(vk.queues[vk.graphicsFamily].queueFlags & VK_QUEUE_GRAPHICS_BIT);
    CHECK(vk.memory.memoryTypeCount && vk.properties.apiVersion >= request.apiVersion);
    CHECK(!vk.extensions.empty() && vk.extensionEnabled(VK_KHR_SWAPCHAIN_EXTENSION_NAME));
    CHECK(!vk.extensionEnabled(VK_EXT_DEVICE_FAULT_EXTENSION_NAME));
    CHECK(!vk.extensionEnabled(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME));
    CHECK(!vk.extensionEnabled(VK_EXT_MESH_SHADER_EXTENSION_NAME));

    // The sandbox disables these optional paths on a Vulkan 1.0 instance even on a modern GPU.
    CHECK(request.meshShader && request.taskShader && request.rayQuery && request.descriptorHeap);
    CHECK(!vk.enabled.meshShader && !vk.enabled.taskShader && !vk.enabled.rayQuery && !vk.enabled.descriptorHeap);
    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(vk.physicalDevice, &supported);
    CHECK(vk.enabled.features.samplerAnisotropy == supported.samplerAnisotropy);
    CHECK(!request.enableSamplerAnisotropy && !request.features.samplerAnisotropy);

    const auto original = vk.device;
    auto duplicate = context.initialize(window, request, DeviceDiagnostics::Fault);
    CHECK(!duplicate && duplicate.error().kind == ErrorKind::InvalidState && vk.device == original);

    Result<> status;
    CHECK(context.waitForShutdown(status, "DeviceContext") && status);
    context.destroy();
    context.destroy();
    CHECK(empty());

    CHECK(context.initialize(window, {}, DeviceDiagnostics::Checkpoints));
    CHECK(!vk.enabled.enableSamplerAnisotropy && !vk.enabled.features.samplerAnisotropy);
    CHECK(context.waitForShutdown(status, "DeviceContext") && status);
    return true; // Exercise destruction of a live, idle context before the window is closed.
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Vulkan device context", 320, 240, true}))
        return 1;
    const bool passed = checkContext(window);
    window.Shutdown();
    return passed ? 0 : 1;
}
