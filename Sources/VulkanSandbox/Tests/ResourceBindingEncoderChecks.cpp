#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Tutorials/ResourceBindingEncoder.h"

#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Tutorial;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Resource binding check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    struct Inspector
    {
        using Access = DrawTrace::Access;
        bool enabled = true;
        uint32_t constants{}, images{}, targets{};
        VkDeviceSize dynamic{}, tail{};
        std::array<uint32_t, 18> slots{};

        bool active() const { return enabled; }

        void buffer(VkBuffer, Access, int binding, VkDeviceSize offset, VkDeviceSize bytes = 0)
        {
            if (binding == 0)
            {
                ++constants;
                dynamic = offset;
            }
            if (binding == 1 && offset == 16)
                tail = bytes;
        }

        void image(const Texture*, Access access, uint32_t mip, uint32_t, int binding, bool, uint32_t element)
        {
            ++images;
            slots[binding] |= 1u << element;
            if (access == Access::Target && binding == 12 && mip == 1)
                ++targets;
        }
    };

    bool record(const VulkanDeviceInfo& vk, VkCommandBuffer cmd)
    {
        constexpr auto graphics = VK_PIPELINE_BIND_POINT_GRAPHICS;
        const auto offset = uint32_t(vk.properties.limits.minUniformBufferOffsetAlignment);
        Buffer scene, storage;
        Texture image;
        SamplerCache cache;
        TextureSamplers samplers;
        Pipelines::Layout catalog;
        DrawBindings sets;
        TextureTable table;
        RenderStats stats;
        Inspector trace;

        CHECK(scene.init(vk, offset + 64, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT));
        CHECK(storage.init(vk, 128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));
        CHECK(image.init(vk, {4, 4}, VK_FORMAT_R8G8B8A8_UNORM, 1, VK_SAMPLE_COUNT_1_BIT, 2,
                         BarrierMode::Synchronization2, VK_IMAGE_USAGE_STORAGE_BIT));
        CHECK(cache.init(vk) && samplers.init(cache, 1.f));
        CHECK(sets.init(vk, 1, 4, 64, true, catalog));
        ResourceBindingEncoder encoder{cmd, sets, nullptr, samplers, table, scene, stats, trace};

        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS);
        image.transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
        CHECK(encoder.begin(0));
        Inputs in;
        CHECK(!encoder.submit(graphics, in, &table));
        in.table[2] = &image;
        CHECK(!encoder.submit(graphics, in));
        in.table.fill(&image);
        in.groundMaps[0] = &image;
        CHECK(!encoder.submit(graphics, in));
        in.groundMaps[1] = &image;
        in.localDepth = &image;
        in.textures[0] = &image;
        in.inputMip = image.levels;
        CHECK(!encoder.submit(graphics, in));
        CHECK(!stats.setAllocations && !trace.constants && !trace.images);

        in.inputMip = 0;
        in.output = &image;
        in.outputLevel = 1;
        in.constants.descriptor = {scene.handle(), 0, 64};
        in.camera = &scene;
        in.vertices = &storage;
        const StorageRange ranges[] = {{16, VK_WHOLE_SIZE, DrawTrace::Access::Input}};
        in.rangeBinding = 1;
        in.storageRanges = ranges;
        CHECK(encoder.submit(graphics, in));
        encoder.push(42u);
        CHECK(stats.descriptorSets == 1 && stats.sampledImages == 8 && stats.uniformBuffers == 2);
        CHECK(trace.tail == 112 && trace.images == 9 && trace.targets == 1);
        CHECK(trace.slots[13] == 15 && trace.slots[15] == 1 && trace.slots[16] == 1 && trace.slots[17] == 1);

        CHECK(encoder.submit(graphics, in));
        CHECK(stats.setHits == 1 && stats.skippedSetBinds == 1 && stats.descriptorSets == 1);
        CHECK(trace.constants == 2 && trace.images == 18);
        in.constants.dynamicOffset = offset;
        CHECK(encoder.submit(graphics, in));
        CHECK(trace.dynamic == offset && stats.setHits == 2 && stats.descriptorSets == 2);
        if (vk.graphicsSupportsCompute())
        {
            CHECK(encoder.submit(VK_PIPELINE_BIND_POINT_COMPUTE, in));
            CHECK(stats.descriptorSets == 3 && stats.setHits == 3);
        }

        trace.enabled = false;
        const auto previous = trace.constants;
        const auto bound = stats.descriptorSets;
        Texture* textures[] = {&image};
        CHECK(table.init(vk.device, sets.setLayout(), catalog.push, samplers[TextureSamplers::Material], textures, 1));
        CHECK(encoder.submit(graphics, in, &table));
        CHECK(stats.skippedSetBinds == 2 && stats.descriptorSets == bound + 1 && stats.sampledImages == bound * 8 + 1);
        CHECK(stats.setAllocations == 1 && stats.setUpdates == 1);
        stats.descriptorCacheEnabled = false;
        CHECK(encoder.submit(graphics, {}));
        CHECK(stats.setAllocations == 2 && stats.setUpdates == 2 && trace.constants == previous);
        CHECK(vkEndCommandBuffer(cmd) == VK_SUCCESS);
        table.destroy(vk.device);
        return true;
    }

    bool run(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.apiVersion = VK_API_VERSION_1_3;
        config.synchronization2 = true;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        info.queueFamilyIndex = vk.graphicsFamily;
        VkCommandPool pool{};
        CHECK(vkCreateCommandPool(vk.device, &info, nullptr, &pool) == VK_SUCCESS);
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = pool;
        alloc.commandBufferCount = 1;
        VkCommandBuffer cmd{};
        const bool ok = vkAllocateCommandBuffers(vk.device, &alloc, &cmd) == VK_SUCCESS && record(vk, cmd);
        vkDestroyCommandPool(vk.device, pool, nullptr);
        return ok;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Resource binding checks", 320, 240, true}))
        return 1;
    const bool success = run(window);
    window.Shutdown();
    return success ? 0 : 1;
}
