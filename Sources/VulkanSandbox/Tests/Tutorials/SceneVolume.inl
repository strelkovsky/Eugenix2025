// Included by SceneRenderer. Volume visibility uses the final opaque depth
// and the same (possibly restored) directional atlas as the forward pass.
static Status prepareVolume(RasterLesson& app, VolumetricLighting& volume, bool sharedDepth,
                              const InstancedScene& scene)
{
    if (!(volume.density >= 0.f && volume.density <= 1.f && volume.range > 0.f && volume.range <= 40.f &&
          volume.falloff >= 0.f && volume.falloff <= 4.f &&
          volume.anisotropy >= -.8f && volume.anisotropy <= .85f &&
          volume.localStrength >= 0.f && volume.localStrength <= 4.f &&
          volume.shafts() >= 0.f && volume.shafts() <= 2.f))
        return fail(ErrorKind::InvalidState, "Invalid volumetric lighting parameters");

    auto& t = volume.targets;
    if (!sharedDepth && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
    if (!t.visibility)
    {
        const VkExtent2D half{(app.color->extent.width + 1) / 2, (app.color->extent.height + 1) / 2};
        EX_ASSIGN(t.visibility, app.texture(half, VK_FORMAT_R16G16_SFLOAT));
    }
    if (volume.localWeight(scene) > 0.f && !t.local)
        EX_ASSIGN(t.local, app.texture(t.visibility->extent, hdr));
    return {};
}

static Status prepareCloudShadow(RasterLesson& app, CloudLayer& clouds, Params& p)
{
    const auto sun = vec3(p.sun);
    const auto right = normalize(cross(vec3(0, 1, 0), sun));
    const auto up = cross(sun, right);
    constexpr float scale = 64.f; // gltfCloudScale in BistroClouds.glsl
    const auto origin = p.eye * scale - vec3(clouds.offset.x, 0.f, clouds.offset.y);
    // The full ray travels up to 1150 m. Snap by 128 texels so a recenter
    // leaves all overlapping samples on the same lattice.
    constexpr float span = 4096.f, step = span / 4.f;
    const auto center = round(vec2(dot(origin, right), dot(origin, up)) / step) * step;
    p.shafts = vec4(p.shafts.x, center, span);
    const CloudLayer::ShadowKey key{center, sun, clouds.coverage, clouds.density};
    if (clouds.cachedShadow == key)
        return {};

    if (!clouds.shadow)
        EX_ASSIGN(clouds.shadow, app.persistentTexture({512, 512}, VK_FORMAT_R16_SFLOAT));

    Inputs inputs{.textures = {nullptr, clouds.noise}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    EX_TRY(app.begin({clouds.shadow}));
    auto projected = app.fullscreen("BistroCloudShadow.frag", inputs);
    app.end();
    if (!projected)
        return projected;
    app.sample(clouds.shadow);
    clouds.cachedShadow = key;
    ++clouds.shadowBuilds;
    return {};
}

static Status resolveVolume(RasterLesson& app, const VolumetricLighting& volume, Texture* depth,
                              Texture* shadowMap, const TemporalAA* taa, Environment* env,
                              const InstancedScene& scene, Params p)
{
    const float phase = taa ? float(taa->targets.frames % 8) * .125f : 0.f;
    p.settings = {volume.range, phase, volume.density / .012f, float(volume.view)};
    p.material = {float(volume.shadows), float(env && env->cloudy()), volume.falloff, volume.anisotropy};

    app.sampleTogether({depth, shadowMap});
    auto* visibility = volume.targets.visibility;
    p.shafts = vec4(volume.shafts(), 0, 0, 0);
    // Both volume shaders statically use binding 9. It is not sampled when span is zero.
    auto* cloudMap = shadowMap;
    if (env && p.clouds.x > 0.f && volume.projectClouds(vec3(p.sun)))
    {
        EX_TRY(prepareCloudShadow(app, env->clouds, p));
        cloudMap = env->clouds.shadow;
    }
    Inputs inputs{.textures = {depth, shadowMap, nullptr, nullptr, cloudMap}};
    const float strength = volume.localWeight(scene);
    auto* local = strength > 0.f ? volume.targets.local : nullptr;
    if (local)
    {
        // Scale only this pass's copy of the packed radiance. Keep the
        // atlas and surface lighting unchanged when adjusting the fog.
        for (size_t i = 1; i < p.lamps.size(); i += 3)
            p.lamps[i] *= vec4(strength, strength, strength, 1.f);
        if (!volume.shadows)
            p.localShadow.x = 0.f;
        inputs.localDepth = p.localShadow.x > 0.f ? scene.localShadowAtlas() : shadowMap;
    }
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    if (local)
        EX_TRY(app.begin({visibility, local}));
    else
        EX_TRY(app.begin({visibility}));
    auto traced = app.fullscreen(local ? "BistroGltfVolumeLocal.frag" : "BistroGltfVolume.frag", inputs);
    app.end();
    if (!traced)
        return traced;

    if (local)
    {
        app.sampleTogether({visibility, local});
        inputs.textures[3] = local;
    }
    else
        app.sample(visibility);
    inputs.textures[2] = visibility;
    // The destination may be the forward target or the resolved SSR image.
    // Preserve its premultiplied coverage so presentation attenuates the sky too.
    app.barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    EX_TRY(app.begin({app.result}, nullptr, !volume.debug()));
    const auto resolve = local ? "BistroGltfVolumeLocalResolve.frag" : "BistroGltfVolumeResolve.frag";
    auto resolved = app.fullscreen(resolve, inputs, {},
                                   volume.debug() ? Blend::Opaque : Blend::Premultiplied);
    app.end();
    return resolved;
}
