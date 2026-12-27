// Included by SceneRenderer. Volume visibility uses the final opaque depth
// and the same (possibly restored) directional atlas as the forward pass.
static Result<> prepareVolume(RasterLesson& app, VolumetricLighting& volume, bool sharedDepth)
{
    if (!(volume.density >= 0.f && volume.density <= 1.f && volume.range > 0.f && volume.range <= 40.f &&
          volume.falloff >= 0.f && volume.falloff <= 4.f &&
          volume.anisotropy >= -.8f && volume.anisotropy <= .85f))
        return fail(ErrorKind::InvalidState, "Invalid volumetric lighting parameters");

    auto& t = volume.targets;
    if (!sharedDepth && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.extent, VK_FORMAT_D32_SFLOAT));
    if (!t.visibility)
    {
        const VkExtent2D half{(app.extent.width + 1) / 2, (app.extent.height + 1) / 2};
        EX_ASSIGN(t.visibility, app.texture(half, VK_FORMAT_R16G16_SFLOAT));
    }
    return {};
}

static Result<> resolveVolume(RasterLesson& app, const VolumetricLighting& volume, Texture* depth,
                              Texture* shadowMap, const TemporalAA* taa, Params p)
{
    const float phase = taa ? float(taa->targets.frames % 8) * .125f : 0.f;
    p.settings = {volume.range, phase, volume.density / .012f, float(volume.view)};
    p.material = {float(volume.shadows), 0.f, volume.falloff, volume.anisotropy};

    app.sampleTogether({depth, shadowMap});
    auto* visibility = volume.targets.visibility;
    Inputs inputs{.textures = {depth, shadowMap}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    app.begin({visibility});
    auto traced = app.fullscreen("BistroGltfVolume.frag", inputs);
    app.end();
    if (!traced)
        return traced;

    app.sample(visibility);
    inputs.textures[2] = visibility;
    // The destination may be the forward target or the resolved SSR image.
    // Preserve its premultiplied coverage so presentation attenuates the sky too.
    app.barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    app.begin({app.result}, nullptr, !volume.debug());
    auto resolved = app.fullscreen("BistroGltfVolumeResolve.frag", inputs, {},
                                   volume.debug() ? Blend::Opaque : Blend::Premultiplied);
    app.end();
    return resolved;
}
