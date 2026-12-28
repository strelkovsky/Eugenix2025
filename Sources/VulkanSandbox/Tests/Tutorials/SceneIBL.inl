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
    SpecularAA specular;
    vec2 parallax;
    InstancedScene::LightData lights;
    float localShadowWeight;
    vec4 emission;
    float wetness;
    vec2 leaves;
    vec4 ground, groundDetail, climate, water;

    bool operator==(const ProbeKey&) const = default;
};

struct CloudLayer
{
    bool enabled{}, shadows = true, visible = true;
    float coverage = .48f, density = .022f;
    vec2 offset{}; // Accumulated XZ wind displacement in metres.
    Texture* noise{}; // Persistent, two adjacent Z slices per texel.
    Texture* layer{}; // Window-dependent, half resolution.
    bool noiseReady{};
    uint32_t builds{};

    // A tile moves with the wind. Its contents depend only on this snapped
    // light-space centre and on the shape and lighting of the cloud deck.
    struct ShadowKey
    {
        vec2 center;
        vec3 sun;
        float coverage, density;
        bool operator==(const ShadowKey&) const = default;
    };
    std::optional<ShadowKey> cachedShadow;
    Texture* shadow{};
    uint32_t shadowBuilds{};

    vec4 parameters() const { return {coverage, offset, density}; }
};

struct Environment
{
    CloudLayer clouds;

    bool cloudy() const { return physicalSky && clouds.enabled && clouds.coverage > 0.f; }

    // Only discontinuous changes invalidate histories. The wind moves every frame.
    vec2 cloudLighting() const
    {
        return cloudy() && clouds.shadows ? vec2(clouds.coverage, clouds.density) : vec2(0.f);
    }

    // Physical sky overrides the optional panorama. Both disabled selects the studio.
    Texture* panorama{};
    Texture* skyView{};
    bool physicalSky{}, night{}, brdfReady{};
    int bakedSky{};
    // Frame.probeFrame.w selects studio / panorama, daylight or moonlight.
    int skyMode() const { return physicalSky ? (night ? 2 : 1) : 0; }
    vec3 skySun{}; // Unit sun in the canonical +X meridian of the baked cubemap.
    float skyYaw{};

    float rotation() const { return physicalSky ? skyYaw : yaw; }

    vec4 frame(ProbeMode probeMode) const
    {
        const float angle = rotation();
        return {std::cos(angle), std::sin(angle), float(probeMode), float(skyMode())};
    }

    bool needsBake(const Sun& sun) const
    {
        // Normalizing a rotated vector can change its Y by a few ULPs.
        return !ready || skyMode() != bakedSky ||
               (physicalSky && std::abs(skySun.y - sun.direction.y) > 1e-6f);
    }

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

static Result<> drawCloudLayer(RasterLesson& app, const Params& p, Texture* noise, Texture* target)
{
    Inputs inputs{.textures = {nullptr, noise}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    app.begin({target});
    auto traced = app.fullscreen("BistroGltfClouds.frag", inputs);
    app.end();
    if (!traced)
        return traced;
    app.sample(target);
    return {};
}

static Result<> renderClouds(RasterLesson& app, Environment& env, const SceneView& view, const Sun& sun,
                             bool projectShadows)
{
    auto& c = env.clouds;
    if (!env.physicalSky || !c.enabled)
        return {};
    if (!(c.coverage >= 0.f && c.coverage <= 1.f && c.density > 0.f && c.density <= .08f &&
          std::isfinite(c.offset.x) && std::isfinite(c.offset.y)))
        return fail(ErrorKind::InvalidState, "Invalid physical sky cloud parameters");
    if ((!c.visible && !projectShadows) || c.coverage == 0.f)
        return {};

    if (!c.noiseReady)
    {
        if (!c.noise)
        {
            EX_ASSIGN(c.noise, app.persistentTexture({256, 256}, VK_FORMAT_R8G8B8A8_UNORM));
            c.noise->repeat = true;
        }
        app.begin({c.noise});
        auto generated = app.fullscreen("BistroCloudNoise.frag");
        app.end();
        if (!generated)
            return generated;
        app.sample(c.noise);
        c.noiseReady = true;
        c.cachedShadow.reset();
        ++c.builds;
    }

    if (!c.visible)
        return {};
    if (!c.layer)
    {
        const VkExtent2D half{(app.color->extent.width + 1) / 2, (app.color->extent.height + 1) / 2};
        EX_ASSIGN(c.layer, app.texture(half, hdr));
    }
    Params p{};
    p.eye = view.eye;
    p.inverseVP = inverse(view.stableVP);
    p.sun = vec4(sun.direction, 0.f);
    p.probeFrame = env.frame(ProbeMode::Global);
    p.clouds = c.parameters();
    return drawCloudLayer(app, p, c.noise, c.layer);
}

static Result<> bakeSky(RasterLesson& app, Environment& env, float elevationSin)
{
    if (!env.skyView)
        EX_ASSIGN(env.skyView, app.persistentTexture({256, 128}, hdr));

    // The atmosphere is rotationally symmetric around world Y. Changing
    // azimuth rotates lookups, while elevation changes the scattering field.
    env.skySun = {std::sqrt(std::max(0.f, 1.f - elevationSin * elevationSin)), elevationSin, 0.f};
    Params p{};
    p.sun = vec4(env.skySun, float(env.night)); // Sky conversion also needs the ground radiance.
    p.probeFrame = env.frame(ProbeMode::Global);
    p.settings = {float(env.skyView->extent.width), float(env.skyView->extent.height), 0.f, 0.f};
    Inputs inputs{};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    app.begin({env.skyView});
    auto traced = app.fullscreen("BistroSkyView.frag", inputs);
    app.end();
    if (!traced)
        return traced;
    app.sample(env.skyView);

    const auto groups = env.source->extent.width / 8;
    app.bindings = {.textures = {env.skyView}, .output = env.source, .sync = ComputeSync::ImageTransition};
    EX_TRY(app.run(RasterLesson::Kernel<vec4>{"BistroGltfSky.comp", p.sun}, groups, groups, 6));
    app.bindings = {};
    return {};
}

static Result<> bakeEnvironment(RasterLesson& app, Environment& env, const Sun& sun)
{
    if (!(env.intensity > 0.f) || !std::isfinite(env.intensity) || !std::isfinite(env.yaw))
        return fail(ErrorKind::InvalidState, "Expected finite IBL rotation and positive intensity");
    if (env.physicalSky)
    {
        if (!(sun.direction.y >= 0.f && sun.direction.y < 1.f &&
              std::abs(dot(sun.direction, sun.direction) - 1.f) < 1e-4f))
            return fail(ErrorKind::InvalidState, "Physical sky requires a unit sun above the horizon and below zenith");
        env.skyYaw = std::atan2(sun.direction.z, sun.direction.x);
    }
    if (!env.needsBake(sun))
        return {};
    env.ready = false;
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
    if (env.physicalSky)
        EX_TRY(bakeSky(app, env, sun.direction.y));
    else
    {
        const auto groups = env.source->extent.width / 8;
        EX_TRY(app.dispatch(env.panorama ? "BistroPanorama.comp" : "BistroEnvironment.comp",
                            {.textures = {env.panorama}, .output = env.source, .sync = ComputeSync::ImageTransition},
                            {}, groups, groups, 6));
    }
    env.source->finishColorImage(app.cmd);
    if (!env.brdfReady)
    {
        EX_TRY(integrateBRDF(app, env.brdf));
        env.brdfReady = true;
    }
    EX_TRY(filterEnvironment(app, env.source, env.diffuse));
    EX_TRY(filterEnvironment(app, env.source, env.specular));
    env.invalidateProbes();
    env.bakedSky = env.skyMode();
    env.ready = true;
    return {};
}
