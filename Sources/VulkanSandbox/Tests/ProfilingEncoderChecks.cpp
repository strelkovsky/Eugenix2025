#include "Render/Vulkan/GpuTimestamps.h"

#include <array>
#include <cstdio>
#include <cstring>

using namespace Eugenix::Vulkan;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Profiling encoder check failed at line %d: %s\n", __LINE__, #expression); \
            return 1; \
        } \
    } while (false)

// Capture commands without requiring optional mesh shader or ray tracing features.
namespace
{
    const auto device = reinterpret_cast<VkDevice>(1);
    const auto cmd = reinterpret_cast<VkCommandBuffer>(2);
    const auto pool = reinterpret_cast<VkQueryPool>(3);
    const auto blas = reinterpret_cast<VkAccelerationStructureKHR>(4);
    VkResult createResult = VK_SUCCESS, readResult = VK_SUCCESS;
    VkQueryPoolCreateInfo info{};
    uint32_t first{}, count{}, written{}, destroys{}, reads{}, writes{}, sizesWritten{}, begins{}, ends{}, labels{}, closed{};
    VkPipelineStageFlagBits stage{};
    bool valid = true;

    VKAPI_ATTR void VKAPI_CALL beginLabel(VkCommandBuffer commands, const VkDebugUtilsLabelEXT* label)
    {
        valid &= commands == cmd && label->pLabelName && labels == closed;
        ++labels;
    }

    VKAPI_ATTR void VKAPI_CALL endLabel(VkCommandBuffer commands)
    {
        valid &= commands == cmd && labels == closed + 1;
        ++closed;
    }

    VKAPI_ATTR void VKAPI_CALL writeSize(VkCommandBuffer commands, uint32_t n,
                                         const VkAccelerationStructureKHR* structures,
                                         VkQueryType type, VkQueryPool handle, uint32_t index)
    {
        valid &= commands == cmd && n == 1 && *structures == blas && handle == pool && !index &&
                 type == VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR && !first && count == 1;
        ++sizesWritten;
    }
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance, const char* name)
{
    if (!std::strcmp(name, "vkCmdBeginDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(beginLabel);
    if (!std::strcmp(name, "vkCmdEndDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(endLabel);
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateQueryPool(VkDevice owner, const VkQueryPoolCreateInfo* create,
                                                const VkAllocationCallbacks*, VkQueryPool* out)
{
    valid &= owner == device && create->sType == VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info = *create;
    *out = pool;
    return createResult;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyQueryPool(VkDevice owner, VkQueryPool handle, const VkAllocationCallbacks*)
{
    valid &= owner == device && handle == pool;
    ++destroys;
}

VKAPI_ATTR void VKAPI_CALL vkCmdResetQueryPool(VkCommandBuffer commands, VkQueryPool handle, uint32_t start, uint32_t n)
{
    valid &= commands == cmd && handle == pool;
    first = start;
    count = n;
    written = 0;
}

VKAPI_ATTR void VKAPI_CALL vkCmdWriteTimestamp(VkCommandBuffer commands, VkPipelineStageFlagBits at,
                                               VkQueryPool handle, uint32_t index)
{
    valid &= commands == cmd && handle == pool && index == first + written && written < count;
    ++written;
    stage = at;
    ++writes;
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginQuery(VkCommandBuffer commands, VkQueryPool handle, uint32_t index,
                                          VkQueryControlFlags flags)
{
    valid &= commands == cmd && handle == pool && index == first + count - 1 && !flags && begins == ends;
    ++begins;
}

VKAPI_ATTR void VKAPI_CALL vkCmdEndQuery(VkCommandBuffer commands, VkQueryPool handle, uint32_t index)
{
    valid &= commands == cmd && handle == pool && index == first + count - 1 && begins == ends + 1;
    ++ends;
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetQueryPoolResults(VkDevice owner, VkQueryPool handle, uint32_t start,
                                                     uint32_t n, size_t bytes, void* data, VkDeviceSize stride,
                                                     VkQueryResultFlags flags)
{
    valid &= owner == device && handle == pool && stride == sizeof(uint64_t) &&
             bytes == n * stride && flags == VK_QUERY_RESULT_64_BIT;
    first = start;
    count = n;
    ++reads;
    if (readResult == VK_SUCCESS)
        for (uint32_t i = 0; i < n; ++i)
            static_cast<uint64_t*>(data)[i] = 0xFFFFFFFEull + 2 * i;
    return readResult;
}

int main()
{
    VulkanDeviceInfo vk;
    vk.device = device;
    vk.graphicsFamily = 0;
    vk.queues.resize(1);
    vk.properties.limits.timestampPeriod = 500'000;
    GpuTimestamps timer;
    CHECK(timer.initialize(vk, 2) && !timer.supported());
    CHECK(timer.begin(cmd, 0) && timer.end(cmd, 0));
    const auto unsupported = timer.read(0);
    CHECK(unsupported && !unsupported->frameMs && !writes);
    vk.queues[0].timestampValidBits = 32;
    CHECK(!timer.initialize(vk, 2, UINT32_MAX));
    CHECK(!timer.initialize(vk, UINT32_MAX, 1));
    CHECK(timer.initialize(vk, 2, 1) && info.queryCount == 6 && info.queryType == VK_QUERY_TYPE_TIMESTAMP);
    CHECK(!timer.read(1) && !timer.begin(cmd, 2) && !timer.end(cmd, 0) && !timer.checkpoint(cmd, 1));
    CHECK(timer.begin(cmd, 1) && first == 3 && count == 3 && stage == VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    CHECK(!timer.begin(cmd, 1) && !timer.read(1) && !timer.end(reinterpret_cast<VkCommandBuffer>(5), 1));
    CHECK(timer.checkpoint(cmd, 1) && !timer.checkpoint(cmd, 1));
    CHECK(timer.end(cmd, 1) && !timer.end(cmd, 1) && !timer.checkpoint(cmd, 1));
    CHECK(stage == VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT && writes == 3 && !reads);
    readResult = VK_NOT_READY;
    const auto pending = timer.read(1);
    CHECK(pending && !pending->frameMs && pending->intervals.empty() && reads == 1);
    readResult = VK_SUCCESS;
    const auto timing = timer.read(1);
    CHECK(timing && timing->frameMs == 2.0 && timing->intervals.size() == 2 && timing->intervals[0] == 1.0);
    CHECK(timer.begin(cmd, 1) && timer.end(cmd, 1) && writes == 5);
    CHECK(timer.read(1) && first == 3 && count == 2);
    timer.shutdown();

    ProfilingEncoder encoder(cmd);
    GpuQueryPool queries;
    createResult = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    CHECK(!queries.initialize(device, VK_QUERY_TYPE_OCCLUSION, 1) && !queries);
    createResult = VK_SUCCESS;
    CHECK(!queries.initialize(device, VK_QUERY_TYPE_OCCLUSION, 0));
    CHECK(!queries.initialize(device, VK_QUERY_TYPE_PIPELINE_STATISTICS, 2));
    CHECK(queries.initialize(device, VK_QUERY_TYPE_MESH_PRIMITIVES_GENERATED_EXT, 3, 2));
    CHECK(!encoder.reset(queries, 0, 3) && !encoder.reset(queries, 3, 1));
    CHECK(!encoder.timestamp(queries, 1, 0, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT));
    CHECK(encoder.reset(queries, 2, 2) && first == 4 && count == 2);
    const auto draw = []() -> Status { return fail(ErrorKind::InvalidState, "draw failed"); };
    CHECK(!encoder.measure(queries, 2, 2, draw) && !begins);
    const auto failure = encoder.measure(queries, 2, 1, draw);
    CHECK(!failure && failure.error().message == "draw failed" && begins == 1 && ends == 1);
    std::array<uint64_t, 2> values{};
    CHECK(!queries.read(0, {}) && !queries.read(3, values));
    readResult = VK_ERROR_DEVICE_LOST;
    const auto lost = queries.read(2, values);
    CHECK(!lost && lost.error().result == VK_ERROR_DEVICE_LOST);
    queries.shutdown();
    queries.shutdown();
    CHECK(destroys == 2);
    CHECK(queries.initialize(device, VK_QUERY_TYPE_OCCLUSION, 2));
    CHECK(encoder.reset(queries, 1, 1) && first == 1 && count == 1);
    CHECK(encoder.measure(queries, 1, 0, [] { return Status{}; }) && begins == 2 && ends == 2);
    CHECK(!encoder.compactSize(queries, blas, writeSize));
    queries.shutdown();
    {
        GpuQueryPool sizes;
        CHECK(sizes.initialize(device, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, 1));
        CHECK(!encoder.compactSize(sizes, blas, nullptr));
        GpuQueryPool moved(std::move(sizes));
        CHECK(!sizes && moved);
        queries = std::move(moved);
        CHECK(!moved && queries);
        CHECK(encoder.compactSize(queries, blas, writeSize) && sizesWritten == 1);
        queries.shutdown();
    }
    CHECK(destroys == 4);
    DebugUtils debug;
    encoder.pass(debug, "Unavailable");
    CHECK(!labels);
    debug.initialize({}, device);
    {
        ProfilingEncoder::Labels scope(debug);
        encoder.pass(debug, "First");
        encoder.pass(debug, "Second");
        CHECK(labels == 2 && closed == 1);
    }
    CHECK(closed == 2 && valid);
    return 0;
}
