// Included by SceneRenderer. The viewer owns the controls, the application owns the images.
enum class ProbeMode { Global, Local, Corrected };

struct LocalProbe
{
    vec3 origin, lower, upper;
    float fade;
    Texture* filtered{};
    vec3 capturedAt{};
    uint32_t captures{};
};

struct ProbeKey
{
    const InstancedScene* scene;
    uint64_t revision;
    size_t objects;
    mat4 lightVP;
    vec3 sun;
    float intensity, yaw;

    bool operator==(const ProbeKey&) const = default;
};

struct Environment
{
    Texture* panorama{}; // Optional equirectangular linear HDR input. Null selects the studio.
    Texture *source{}, *diffuse{}, *specular{}, *brdf{};
    float intensity = 1.f, yaw{}; // Rotation about world Y in radians.
    bool ready{};

    // World-space boxes for the normalized viewer. Only the capture origin affects the image.
    ProbeMode mode = ProbeMode::Global;
    std::array<LocalProbe, 2> probes{{
        {{-.625f, 0, .45f}, {-2, -2, -2}, {.48f, 2, 2}, .55f},
        {{ .625f, 0, .45f}, {-.48f, -2, -2}, {2, 2, 2}, .55f}
    }};
    Texture *capture{}, *depth{}, *shadow{};
    Buffer* stream{};
    std::optional<ProbeKey> cached;
    uint32_t refreshed{};
    void invalidateProbes() { cached.reset(); }
};

static bool graphicsCompute(const RasterLesson& app)
{
    uint32_t count{};
    vkGetPhysicalDeviceQueueFamilyProperties(app._physicalDevice, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(app._physicalDevice, &count, families.data());
    return (families[*app._queueFamilyIndices.graphics].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
}

static bool supportsIBL(const RasterLesson& app)
{
    VkFormatProperties format{};
    vkGetPhysicalDeviceFormatProperties(app._physicalDevice, hdr, &format);
    constexpr auto required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                              VK_FORMAT_FEATURE_BLIT_DST_BIT;
    return (format.optimalTilingFeatures & required) == required && graphicsCompute(app);
}

static Result<> integrateBRDF(RasterLesson& app, Texture* target)
{
    target->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
    EX_TRY(app.dispatch("BistroBRDF.comp", {.output = target, .sync = ComputeSync::ImageTransition},
                        {}, (target->extent.width + 7) / 8, (target->extent.height + 7) / 8));
    app.sample(target);
    return {};
}

// The same convolution serves captured Bistro probes and the viewer's HDR environment.
// One output level stores E/pi. A mip chain stores successive GGX roughness levels.
static Result<> filterEnvironment(RasterLesson& app, Texture* source, Texture* target, bool keepCoverage = false)
{
    struct alignas(16) Bake
    {
        float roughness;
        uint32_t samples;
    };

    const auto* kernel = keepCoverage ? "BistroLocalIBL.comp" : "BistroIBL.comp";
    target->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
    app.bindings = {.cube = source, .output = target, .sync = ComputeSync::ImageTransition};
    for (uint32_t mip = 0; mip < target->levels; ++mip)
    {
        app.bindings.outputLevel = mip;
        const auto count = ((target->extent.width >> mip) + 7) / 8;
        const bool diffuse = target->levels == 1;
        const float roughness = diffuse ? -1.f : float(mip) / float(target->levels - 1);
        const uint32_t samples = diffuse ? 1024u : mip <= 2 ? 128u : 512u;
        EX_TRY(app.run(RasterLesson::Kernel<Bake>{kernel, {roughness, samples}}, count, count, 6));
    }
    app.sample(target);
    app.bindings = {};
    return {};
}

static Result<> bakeEnvironment(RasterLesson& app, Environment& env)
{
    if (!(env.intensity > 0.f) || !std::isfinite(env.intensity) || !std::isfinite(env.yaw))
        return fail(ErrorKind::InvalidState, "Expected finite IBL rotation and positive intensity");
    if (env.ready)
        return {};
    if (!env.source)
    {
        if (!supportsIBL(app))
            return fail(ErrorKind::Unsupported, "IBL requires graphics queue compute and filterable RGBA16F storage");
        EX_ASSIGN(env.source, app.persistentTexture({512, 512}, hdr, 6, 10));
        EX_ASSIGN(env.diffuse, app.persistentTexture({32, 32}, hdr, 6));
        EX_ASSIGN(env.specular, app.persistentTexture({256, 256}, hdr, 6, 7));
        EX_ASSIGN(env.brdf, app.persistentTexture({256, 256}, hdr));
    }

    env.source->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
    const auto groups = env.source->extent.width / 8;
    EX_TRY(app.dispatch(env.panorama ? "BistroPanorama.comp" : "BistroEnvironment.comp",
                        {.textures = {env.panorama}, .output = env.source, .sync = ComputeSync::ImageTransition},
                        {}, groups, groups, 6));
    env.source->finishColorImage(app.cmd);
    EX_TRY(integrateBRDF(app, env.brdf));
    EX_TRY(filterEnvironment(app, env.source, env.diffuse));
    EX_TRY(filterEnvironment(app, env.source, env.specular));
    env.invalidateProbes();
    env.ready = true;
    return {};
}
