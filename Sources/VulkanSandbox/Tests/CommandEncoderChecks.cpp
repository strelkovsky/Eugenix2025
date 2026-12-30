#include "Runtime/CommandEncoder.h"
#include <cstdio>

using namespace Eugenix::Vulkan;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Command encoder check failed at line %d: %s\n", __LINE__, #expression); \
            return 1; \
        } \
    } while (false)

namespace
{
    struct Inspector
    {
        DrawTrace calls;
        std::vector<VkBuffer> buffers;
        void buffer(VkBuffer handle) { buffers.push_back(handle); }
    };

    // Test-only Vulkan entry points capture the actual arguments independently of DrawTrace.
    const auto cmd = reinterpret_cast<VkCommandBuffer>(uintptr_t(1));
    const auto pipeline = reinterpret_cast<VkPipeline>(uintptr_t(2));
    const auto data = reinterpret_cast<VkBuffer>(uintptr_t(3));
    const auto counter = reinterpret_cast<VkBuffer>(uintptr_t(4));
    unsigned graphics{}, compute{}, vertex{}, index{}, draws{}, indexed{}, indirect{}, counted{}, meshes{}, dispatches{};
    bool valid = true;

    void VKAPI_CALL mesh(VkCommandBuffer buffer, VkBuffer args, VkDeviceSize offset, uint32_t count, uint32_t stride)
    {
        valid &= buffer == cmd && args == data && offset == 48 && count == 2 && stride == 12;
        ++meshes;
    }
}

extern "C"
{
    VKAPI_ATTR void VKAPI_CALL vkCmdBindPipeline(VkCommandBuffer buffer, VkPipelineBindPoint point, VkPipeline handle)
    {
        valid &= buffer == cmd && handle == pipeline;
        if (point == VK_PIPELINE_BIND_POINT_GRAPHICS)
            ++graphics;
        else if (point == VK_PIPELINE_BIND_POINT_COMPUTE)
            ++compute;
        else
            valid = false;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer buffer, uint32_t slot, uint32_t count,
                                                     const VkBuffer* handles, const VkDeviceSize* offsets)
    {
        valid &= buffer == cmd && slot == 1 && count == 1 && handles[0] == data && offsets[0] == 16;
        ++vertex;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdBindIndexBuffer(VkCommandBuffer buffer, VkBuffer handle,
                                                   VkDeviceSize offset, VkIndexType type)
    {
        valid &= buffer == cmd && handle == data && offset == 8 && type == VK_INDEX_TYPE_UINT16;
        ++index;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer buffer, uint32_t count, uint32_t copies,
                                         uint32_t first, uint32_t start)
    {
        valid &= buffer == cmd && count == 8 && copies == 2 && first == 5 && start == 9;
        ++draws;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexed(VkCommandBuffer buffer, uint32_t count, uint32_t copies,
                                                uint32_t first, int32_t base, uint32_t start)
    {
        valid &= buffer == cmd && count == 5 && copies == 3 && first == 2 && base == -4 && start == 7;
        ++indexed;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexedIndirect(VkCommandBuffer buffer, VkBuffer args, VkDeviceSize offset,
                                                        uint32_t count, uint32_t stride)
    {
        valid &= buffer == cmd && args == data && offset == 64 && count == 4 && stride == 32;
        ++indirect;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdDrawIndexedIndirectCount(VkCommandBuffer buffer, VkBuffer args,
                                                             VkDeviceSize offset, VkBuffer counts,
                                                             VkDeviceSize countOffset, uint32_t capacity, uint32_t stride)
    {
        valid &= buffer == cmd && args == data && offset == 128 && counts == counter &&
                 countOffset == 12 && capacity == 17 && stride == 20;
        ++counted;
    }

    VKAPI_ATTR void VKAPI_CALL vkCmdDispatch(VkCommandBuffer buffer, uint32_t x, uint32_t y, uint32_t z)
    {
        valid &= buffer == cmd && x == 3 && y == 6 && z == 2;
        ++dispatches;
    }
}

int main()
{
    RenderStats stats;
    Inspector passes;
    Pipelines::Catalog catalog;
    catalog.enabled = true;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    catalog.created(pipeline, info, {}, nullptr, 1., {});
    CommandEncoder encoder(stats, passes, catalog);
    const auto bind = [&]
    {
        encoder.bindGraphics(pipeline, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        encoder.bindVertex(1, data, 16);
        encoder.bindIndex(data, VK_INDEX_TYPE_UINT16, 8);
    };
    const auto empty = []() -> Status { return {}; };
    CHECK(!encoder.record({}, true, empty));

    passes.calls.start(1);
    passes.calls.begin("Commands");
    bool nested{};
    auto result = encoder.record(cmd, true, [&]() -> Status
    {
        bind();
        nested = bool(encoder.record(cmd, false, empty));
        passes.calls.buffer(counter, DrawTrace::Access::Input, 0);
        encoder.draw(8, 2, 5, 9);
        bind();
        encoder.drawIndexed(5, 3, 2, -4, 7);
        encoder.drawIndexedIndirect(data, 64, 4, 32);
        encoder.drawIndexedIndirectCount(data, 128, counter, 12, 17, 20);
        encoder.drawMeshTasksIndirect(mesh, data, 48, 2, 12);
        encoder.bindCompute(pipeline);
        encoder.bindCompute(pipeline);
        encoder.dispatch(3, 6, 2);
        return fail(ErrorKind::Asset, "Stop recording");
    });
    passes.calls.end();
    CHECK(!nested && !result && result.error().message == "Stop recording");
    CHECK(graphics == 1 && compute == 1 && vertex == 1 && index == 1);
    CHECK(draws == 1 && indexed == 1 && indirect == 1 && counted == 1 && meshes == 1 && dispatches == 1);
    CHECK(passes.buffers.size() == 8 && passes.buffers[6] == counter);
    CHECK(stats.drawCalls == 5 && stats.dispatches == 1);
    CHECK(stats.draws == 2 && stats.instances == 5 && stats.triangles == 21);
    CHECK(stats.bindings.pipeline.issued == 2 && stats.bindings.pipeline.skipped == 2);
    CHECK(stats.bindings.vertex.skipped == 1 && stats.bindings.index.skipped == 1);
    const auto entry = catalog.live().find(pipeline);
    CHECK(entry != catalog.live().end() && entry->second.pending == 2);

    const auto& rows = passes.calls.frame().rows;
    CHECK(rows.size() == 6 && passes.calls.frame().indirect == 3 && passes.calls.frame().dispatches == 1);
    CHECK(rows[0].command.first == 5 && rows[0].command.firstInstance == 9 && rows[0].resources.size() == 1);
    // Pipeline cache hit must still drop the descriptor from the previous draw.
    CHECK(rows[1].resources.size() == 1 && rows[1].resources[0].role == DrawTrace::Role::Index);
    CHECK(rows[1].command.base == -4 && rows[1].command.firstInstance == 7);
    CHECK(rows[2].command.stride == 32 && rows[2].resources.back().offset == 64);
    CHECK(rows[3].command.count == 17 && rows[3].resources.back().buffer == counter);
    CHECK(rows[3].resources.back().offset == 12 && rows[4].command.kind == DrawTrace::Kind::Mesh);
    CHECK(rows[5].command.groups.depth == 2);

    // Reusing a VkCommandBuffer handle never reuses a previous recording's bindings.
    stats = {};
    CHECK(encoder.record(cmd, true, [&]() -> Status { bind(); return {}; }));
    CHECK(graphics == 2 && vertex == 2 && index == 2 && stats.bindings.pipeline.skipped == 0);
    CHECK(encoder.record(cmd, false, [&]() -> Status { bind(); bind(); return {}; }));
    CHECK(graphics == 4 && vertex == 4 && index == 4 && !stats.bindings.enabled);
    CHECK(valid);
    return 0;
}
