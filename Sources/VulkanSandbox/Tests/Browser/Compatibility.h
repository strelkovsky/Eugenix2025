#pragma once

#include <format>
#include "Catalog.h"
#include "Render/Vulkan/GpuCapabilities.h"
#include "Render/Vulkan/VulkanConfig.h"

namespace Eugenix::Vulkan::Browser
{
    enum class Compatibility { Ready, Fallback, Missing, Unknown };

    struct Requirement
    {
        std::string name;
        bool required{}, supported{}, known{};
    };

    struct Assessment
    {
        const TestEntry* sample{};
        Compatibility status{};
        std::vector<Requirement> checks;

        void check(std::string name, bool supported, bool required = true, bool known = true)
        {
            checks.push_back({std::move(name), required, supported, known});
            if (status == Compatibility::Missing)
                return;
            if (!known)
                status = Compatibility::Unknown;
            else if (!supported && required)
                status = Compatibility::Missing;
            else if (!supported && status == Compatibility::Ready)
                status = Compatibility::Fallback;
        }
    };

    inline Assessment assess(const TestEntry& sample, const VulkanConfig& vk, const GpuCapabilities& gpu)
    {
        Assessment result{&sample};
        const auto& limits = gpu.properties.limits;
        const auto& f = vk.features;
        result.check(std::format("Vulkan {}.{}", VK_API_VERSION_MAJOR(vk.apiVersion), VK_API_VERSION_MINOR(vk.apiVersion)),
                     std::min(gpu.loader, gpu.properties.apiVersion) >= vk.apiVersion);
        const auto usage = vk.forcedImageUsage.value_or(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        result.check("Swapchain surface usage", (gpu.surface.supportedUsageFlags & usage) == usage);
        if (vk.forcedPresentMode)
            result.check("Requested present mode", std::ranges::find(gpu.modes, *vk.forcedPresentMode) != gpu.modes.end());

        for (auto size : sample.compute)
            if (size.x)
                result.check(std::format("Compute on graphics queue  {} x {}", size.x, size.y),
                             gpu.compute() && limits.maxComputeWorkGroupSize[0] >= size.x &&
                             limits.maxComputeWorkGroupSize[1] >= size.y &&
                             limits.maxComputeWorkGroupInvocations >= size.x * size.y);

        if (f.geometryShader) result.check("Geometry shader", gpu.core.geometryShader);
        if (f.tessellationShader) result.check("Tessellation shader", gpu.core.tessellationShader);
        if (f.wideLines) result.check("Wide lines", gpu.core.wideLines);
        if (f.largePoints) result.check("Large points", gpu.core.largePoints);
        if (f.fillModeNonSolid) result.check("Non-solid fill", gpu.core.fillModeNonSolid);
        if (f.independentBlend) result.check("Independent blending", gpu.core.independentBlend);
        if (f.depthClamp) result.check("Depth clamp", gpu.core.depthClamp);
        if (f.fragmentStoresAndAtomics) result.check("Fragment stores and atomics", gpu.core.fragmentStoresAndAtomics);
        if (vk.enableSamplerAnisotropy || vk.optionalSamplerAnisotropy)
            result.check("Sampler anisotropy", gpu.core.samplerAnisotropy, vk.enableSamplerAnisotropy);
        if (vk.optionalTextureCompressionBC)
            result.check("BC texture compression", gpu.core.textureCompressionBC, false);
        if (f.multiDrawIndirect || vk.optionalMultiDrawIndirect)
            result.check("Multi-draw indirect", gpu.core.multiDrawIndirect, f.multiDrawIndirect);
        if (vk.optionalIndirectFirstInstance || (vk.optionalMultiDrawIndirect && vk.descriptorIndexing))
            result.check("Indirect first instance", gpu.core.drawIndirectFirstInstance, false);
        if (vk.memoryBudget)
            result.check("Memory budget", gpu.has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME), false);

        auto feature = [&](const char* name, bool available, bool required = true)
        {
            result.check(name, available, required, gpu.extended);
        };
        if (vk.enableDynamicRendering) feature("Dynamic rendering", gpu.dynamicRendering);
        if (vk.synchronization2) feature("Synchronization 2", gpu.sync2);
        if (vk.useTimelineSemaphore) feature("Timeline semaphores", gpu.timeline);
        if (vk.drawParameters) feature("Shader draw parameters", gpu.drawParameters);
        if (vk.demoteToHelper) feature("Demote to helper invocation", gpu.demote);
        if (vk.drawIndirectCount || vk.optionalMultiDrawIndirect)
            feature("Indirect draw count", gpu.indirectCount && gpu.core.multiDrawIndirect, vk.drawIndirectCount);
        if (vk.descriptorIndexing) feature("Non-uniform sampled images", gpu.nonUniformImages, false);
        if (vk.descriptorHeap) feature("Descriptor heap", gpu.descriptorHeap, false);
        if (vk.shaderFloat16) feature("Shader FP16", gpu.fp16, false);
        if (vk.fp16VectorWidth)
            result.check(std::format("Cooperative Vector FP16 x{} ({})", vk.fp16VectorWidth,
                                     vk.fp16VectorStage == VK_SHADER_STAGE_FRAGMENT_BIT ? "fragment" : "compute"),
                         gpu.vectorProduct(vk.fp16VectorWidth, vk.fp16VectorStage, vk.vectorDeviceScope), false, gpu.extended);
        if (vk.meshShader)
        {
            feature("Mesh shader", gpu.mesh, false);
            if (vk.taskShader) feature("Task shader with vertex stores", gpu.task, false);
            if (vk.meshShaderQueries) feature("Mesh shader queries", gpu.meshQueries, false);
            if (vk.meshShaderNarrowStorage) feature("8/16-bit mesh storage", gpu.mesh && gpu.narrowStorage, false);
        }
        if (vk.rayQuery)
        {
            const bool rays = gpu.rayQuery && gpu.compute() && (!vk.descriptorIndexing || gpu.nonUniformImages);
            feature("Ray queries with acceleration structures", rays, false);
            if (vk.opacityMicromap) feature("Opacity micromaps", rays && gpu.micromap && gpu.sync2, false);
            if (vk.clusterAcceleration) feature("Cluster acceleration structures", rays && gpu.clusters, false);
        }
        return result;
    }
} // namespace Eugenix::Vulkan::Browser
