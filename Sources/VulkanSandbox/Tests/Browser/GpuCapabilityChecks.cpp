#include "Compatibility.h"

#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Browser;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    TestEntry test{"82", "Compute", nullptr, true, Tools, Topic::Compute, "Vectors", {Workgroup{64, 1}}};
    VulkanConfig vk;
    vk.apiVersion = VK_API_VERSION_1_3;
    vk.enableDynamicRendering = vk.synchronization2 = true;
    GpuCapabilities gpu;
    gpu.properties.apiVersion = gpu.loader = VK_API_VERSION_1_3;
    gpu.surface.supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    gpu.queues.resize(1);
    gpu.queues[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    auto& limits = gpu.properties.limits;
    limits.maxComputeWorkGroupInvocations = 256;
    limits.maxComputeWorkGroupSize[0] = 256;
    limits.maxComputeWorkGroupSize[1] = 16;
    auto status = [&] { return assess(test, vk, gpu).status; };
    CHECK(status() == Compatibility::Unknown);
    gpu.extended = true;
    CHECK(status() == Compatibility::Missing);
    gpu.dynamicRendering = gpu.sync2 = true;
    CHECK(status() == Compatibility::Ready);
    gpu.loader = VK_API_VERSION_1_2;
    CHECK(status() == Compatibility::Missing);
    gpu.loader = VK_API_VERSION_1_3;
    vk.shaderFloat16 = true;
    vk.fp16VectorWidth = 16;
    CHECK(status() == Compatibility::Fallback);
    gpu.cooperative = gpu.fp16 = gpu.memoryModel = true;
    gpu.vectors = {1, 16, VK_SHADER_STAGE_COMPUTE_BIT, true};
    CHECK(status() == Compatibility::Ready);
    vk.fp16VectorStage = VK_SHADER_STAGE_FRAGMENT_BIT;
    CHECK(status() == Compatibility::Fallback);
    gpu.vectors.stages |= VK_SHADER_STAGE_FRAGMENT_BIT;
    vk.vectorDeviceScope = true;
    CHECK(status() == Compatibility::Fallback);
    gpu.deviceScope = true;
    CHECK(status() == Compatibility::Ready);
    gpu.vectors.maxWidth = 8;
    CHECK(status() == Compatibility::Fallback);
    gpu.queues[0].queueFlags = VK_QUEUE_GRAPHICS_BIT;
    CHECK(status() == Compatibility::Missing);

    vk = {};
    gpu.queues[0].queueFlags |= VK_QUEUE_COMPUTE_BIT;
    test.compute = {Workgroup{256, 1}, Workgroup{16, 16}};
    CHECK(status() == Compatibility::Ready);
    limits.maxComputeWorkGroupSize[0] = 128;
    CHECK(status() == Compatibility::Missing);
    limits.maxComputeWorkGroupSize[0] = 256;
    limits.maxComputeWorkGroupSize[1] = 8;
    CHECK(status() == Compatibility::Missing);
    test.compute = {};
    vk.features.tessellationShader = VK_TRUE;
    vk.descriptorIndexing = true;
    CHECK(status() == Compatibility::Missing);
    gpu.core.tessellationShader = true;
    CHECK(status() == Compatibility::Fallback);
    gpu.nonUniformImages = true;
    CHECK(status() == Compatibility::Ready);
    vk.forcedImageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    CHECK(status() == Compatibility::Missing);
    return 0;
}
