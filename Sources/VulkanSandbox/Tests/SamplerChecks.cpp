#include "Render/Vulkan/Sampler.h"

#include "App/Window.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/TextureTable.h"

#include <cstdio>
#include <limits>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<SamplerCache>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Sampler check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    bool checkSamplers(const VulkanDeviceInfo& vk)
    {
        SamplerCache cache;
        CHECK(!cache.get({}) && cache.init(vk) && !cache.init(vk));
        auto desc = SamplerDesc::linear();
        desc.minLod = 3.f;
        desc.maxLod = 2.f;
        CHECK(!cache.get(desc) && !cache.size());
        desc.minLod = std::numeric_limits<float>::quiet_NaN();
        CHECK(!cache.get(desc) && !cache.size());

        TextureSamplers filters;
        CHECK(filters.init(cache, 1.f));
        CHECK(cache.size() == 6 && filters[TextureSamplers::Repeat] == filters[TextureSamplers::Material]);
        CHECK(filters.descriptions[TextureSamplers::Panorama].addressModeU == VK_SAMPLER_ADDRESS_MODE_REPEAT);
        CHECK(filters.descriptions[TextureSamplers::Panorama].addressModeV == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        const auto& shadow = filters.descriptions[TextureSamplers::Shadow];
        CHECK(shadow.compareEnable && shadow.compareOp == VK_COMPARE_OP_LESS_OR_EQUAL &&
              shadow.borderColor == VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);

        const float limit = vk.enabled.enableSamplerAnisotropy ? vk.properties.limits.maxSamplerAnisotropy : 1.f;
        CHECK(filters.init(cache, limit + 1.f));
        const auto& material = filters.descriptions[TextureSamplers::Material];
        CHECK(material.maxAnisotropy == limit && bool(material.anisotropyEnable) == (limit > 1.f));
        const auto count = cache.size();
        CHECK(count == (limit > 1.f ? 7u : 6u));
        CHECK(cache.get(SamplerDesc::linear(true, limit)) == filters[TextureSamplers::Material]);
        CHECK(cache.size() == count);

        desc.minLod = 1.f;
        VkSamplerCreateInfo info{};
        const auto first = cache.get(desc, &info);
        CHECK(first && info.minLod == 1.f && info.maxLod == 2.f);
        CHECK(cache.get(desc, &info) == *first && info.maxLod == 2.f && cache.size() == count + 1);
        desc.maxLod = 3.f;
        CHECK(cache.get(desc) && cache.size() == count + 2);

        Texture texture;
        CHECK(filters.select(texture, false) == filters[TextureSamplers::Clamp]);
        texture.repeat = true;
        CHECK(filters.select(texture, false) == filters[TextureSamplers::Repeat]);
        CHECK(filters.select(texture, false, *first) == *first);
        texture.panorama = true;
        CHECK(filters.select(texture, false, *first) == filters[TextureSamplers::Panorama]);
        texture.nearest = true;
        CHECK(filters.select(texture, false, *first) == filters[TextureSamplers::NearestRepeat]);
        texture.format = VK_FORMAT_D32_SFLOAT;
        CHECK(filters.select(texture, false) == filters[TextureSamplers::Nearest]);
        CHECK(filters.select(texture, true) == filters[TextureSamplers::Shadow]);

        TextureTable table;
        CHECK(table.prepareFilters(cache) && !table.prepareFilters(cache));
        CHECK(table.materialFilter(true) == filters[TextureSamplers::Repeat]);
        CHECK(table.materialFilter(false) == filters[TextureSamplers::Clamp]);
        const auto populated = cache.size();
        for (uint32_t i = 0; i < table.filters.size(); ++i)
        {
            table.level = i;
            CHECK(cache.get(SamplerDesc::linear(true, float(1u << i))) == table.materialFilter(true));
            CHECK(cache.get(SamplerDesc::linear(false, float(1u << i))) == table.materialFilter(false));
        }
        table.destroy(vk.device);
        CHECK(cache.size() == populated && cache.get(SamplerDesc::linear()) == filters[TextureSamplers::Clamp]);
        std::printf("Sampler cache | AF limit %.1f | %zu unique samplers\n", limit, populated);
        cache.reset();
        cache.reset();
        CHECK(!cache.size() && !cache.get(desc));
        CHECK(cache.init(vk) && cache.get(desc));
        return true;
    }

    bool run(const Eugenix::Window& window, bool optionalAF)
    {
        VulkanDeviceContext context;
        VulkanConfig config;
        config.apiVersion = VK_API_VERSION_1_1;
        config.optionalSamplerAnisotropy = optionalAF;
        CHECK(context.initialize(window, config, DeviceDiagnostics::Off));
        return checkSamplers(context.info());
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Sampler cache", 320, 240, true}))
        return 1;
    const bool success = run(window, false) && run(window, true);
    window.Shutdown();
    return success ? 0 : 1;
}
