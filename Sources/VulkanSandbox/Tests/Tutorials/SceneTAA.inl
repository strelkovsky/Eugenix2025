// Included by SceneRenderer. The projection offset is in render-target UV.
TemporalAA::Key lightingKey(const InstancedScene& scene, const Sun& sun, const Environment* env,
                            const ScreenReflections* ssr, const AmbientOcclusion* ao, const ContactShadows* contacts,
                            const VolumetricLighting* volume, const GlobalIllumination* gi) const
{
    TemporalAA::Key key{&scene, scene.staticRevision, scene.graph.size(), vec4(sun.direction, sun.angularRadius)};
    key.weather = weather.settings();
    key.leaves = leaves.settings();
    key.specular = specularAA;
    key.parallax = parallaxSettings();
    key.lights = scene.packedLights;
    key.emission = scene.emission.parameters();
    key.localShadowWeight = scene.localShadowWeight();
    key.volume = volume ? volume->settings() : vec4(0.f);
    key.volumeShadows = volume && volume->shadows;
    key.localVolume = volume ? volume->localWeight(scene) : 0.f;
    key.shafts = volume ? volume->shafts() : 0.f;
    key.contacts = contacts ? contacts->settings() : vec4(0.f);
    key.gi = gi ? gi->settings() : vec4(0.f);
    key.ao = ao ? ao->settings() : vec4(0.f);
    key.cascades = sun.cascades[0].z > 0.f;
    key.debugCascades = sun.showCascades;
    if (env)
    {
        key.cloudLighting = env->cloudLighting();
        key.environment = vec4(env->intensity, env->rotation(), float(env->mode), 1.f + float(env->skyMode()));
        if (env->mode != ProbeMode::Global)
            for (size_t i = 0; i < env->probes.size(); ++i)
            {
                const auto& box = env->probes[i];
                key.probes[i] = {vec4(box.origin, box.fade), vec4(box.lower, 0), vec4(box.upper, 0)};
            }
    }
    if (ssr)
    {
        key.reflections = true;
        key.filter = ssr->filter;
        key.objectMotion = ssr->usesMotion();
        key.trace = {ssr->nearPlane, ssr->maxDistance, ssr->thickness, ssr->spatialStrength};
    }
    return key;
}

void prepareJitter(RasterLesson& app, TemporalAA& taa, mat4& rasterVP) const
{
    auto& t = taa.targets;
    const auto size = app.color->extent;
    // Keep the 16-phase kernel and display-space velocity at the native DRS level too.
    t.reconstruct = taa.dynamicResolution || app.cameraScaled();
    const auto offset = taaJitter(static_cast<unsigned>(t.frames), t.reconstruct);
    t.jitter = {offset[0] / size.width, offset[1] / size.height};
    for (int i = 0; i < 4; ++i)
    {
        rasterVP[i].x += 2.f * t.jitter.x * rasterVP[i].w;
        rasterVP[i].y += 2.f * t.jitter.y * rasterVP[i].w;
    }
}

static Result<> prepareMotion(RasterLesson& app, const InstancedScene& scene, MotionStream& stream, Texture*& target)
{
    if (!target)
        EX_ASSIGN(target, app.texture(app.color->extent));

    const size_t count = scene.graph.size();
    if (stream.previousWorld.size() != count)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(app._physicalDevice, &props);
        // Float IDs are exact up to 2^24, independent of the transform's mirror sign.
        if (count > (1u << 24) || count > props.limits.maxStorageBufferRange / sizeof(mat4))
            return fail(ErrorKind::Unsupported, "Motion transform stream exceeds node or SSBO limits");
        const auto bytes = count * sizeof(mat4);
        if (!stream.previousTransforms || stream.previousTransforms->size() < bytes)
            EX_ASSIGN(stream.previousTransforms, app.frameStorage(bytes));
        stream.previousWorld.resize(count, mat4(0.f));
    }
    // One delta per patch instead of a previous matrix for every generated tuft.
    for (auto node : scene.grassNodes)
    {
        const auto& current = scene.graph[node];
        if (!current.worldVisible)
            continue;
        auto& old = stream.previousWorld[node];
        old = old == current.world ? mat4(1.f) : old * inverse(current.world);
    }
    return stream.previousTransforms->write(stream.previousWorld.data(), count * sizeof(mat4));
}

static Result<> resolveTAA(RasterLesson& app, TemporalAA& taa, Texture* motion, const mat4& rasterVP,
                           bool exportMotion)
{
    auto& t = taa.targets;
    // The two history pairs always match the display, even for a smaller input.
    const auto write = t.frames & 1;
    const auto read = write ^ 1;
    if (!t.color[write])
    {
        EX_ASSIGN(t.color[write], app.texture(app.extent));
        // Signed receiver depth, actual history contribution and unjittered display velocity.
        EX_ASSIGN(t.depth[write], app.texture(app.extent, VK_FORMAT_R16G16B16A16_SFLOAT));
    }

    if (exportMotion && !t.displayMotion)
        EX_ASSIGN(t.displayMotion, app.texture(app.extent));

    // Always bind readable images on a cut. The shader ignores these placeholders.
    app.sampleTogether({app.result, motion});
    auto* previous = t.frames ? t.color[read] : app.result;
    auto* previousDepth = t.frames ? t.depth[read] : motion;
    // After a raster change keep the display history, but trust high-frequency
    // details less for the first four resolves on the new sampling grid.
    const auto raster = app.result->extent;
    const bool changed = raster.width != t.previousRaster.width || raster.height != t.previousRaster.height;
    constexpr unsigned recovery = 4;
    const unsigned remaining = !t.frames ? 0 : changed ? recovery : t.transitionFrames;
    const float transition = float(remaining) / recovery;
    const std::array<vec4, 3> frame{vec4(t.jitter, app.extent.width, app.extent.height),
                                    vec4(float(t.frames), taa.historyWeight, t.previousJitter),
                                    vec4(taa.antiGhosting, float(taa.stability), transition, 0)};
    Inputs inputs{.textures = {app.result, motion, previous, previousDepth}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(frame.data(), sizeof(frame)));
    if (exportMotion)
        app.begin({t.color[write], t.depth[write], t.displayMotion});
    else
        app.begin({t.color[write], t.depth[write]});
    const char* shader = exportMotion ? "BistroGltfTSRMotion.frag" :
                         t.reconstruct ? "BistroGltfTSR.frag" : "BistroGltfTAA.frag";
    auto result = app.fullscreen(shader, inputs);
    app.end();
    if (!result)
        return result;

    if (exportMotion)
        app.sampleTogether({t.color[write], t.depth[write], t.displayMotion});
    else
        app.sampleTogether({t.color[write], t.depth[write]});
    app.result = t.color[write];
    t.previousRaster = raster;
    t.transitionFrames = remaining ? remaining - 1 : 0;
    t.previousJitter = t.jitter;
    t.previousVP = rasterVP;
    ++t.frames;
    return {};
}
