// Included by SceneRenderer. Work in scene-linear HDR between TAA and bloom.
struct DepthOfField
{
    static constexpr Bistro::DepthOfField defaults{.enabled = false, .distance = 2.f, .pupil = 40.f,
                                                    .radius = 12.f, .highlights = .7f};
    Bistro::DepthOfField settings = defaults;
    float focus = 2.f;

    struct Targets
    {
        Texture *depth{}, *camera{}, *packed{}, *nearLayer{}, *farLayer{}, *resolved{};
        bool motionDepth{};
    } targets;

    bool active() const { return settings.enabled && (settings.visualize || settings.pupil > 0.f); }
};

static Status resolveFocus(RasterLesson& app, DepthOfField& effect, Inputs& display, const Push& sky,
                             float focalPixels, float nearPlane, float farPlane)
{
    auto& t = effect.targets;
    const auto& s = effect.settings;
    if (!t.camera || !(effect.focus > 0.f && nearPlane > 0.f && farPlane > nearPlane && focalPixels > 0.f &&
                       s.pupil >= 0.f && s.pupil <= 100.f && s.radius >= 1.f && s.radius <= 20.f &&
                       s.highlights >= 0.f && s.highlights <= 2.f))
        return fail(ErrorKind::InvalidState, "Invalid depth of field parameters");

    if (!t.resolved)
        EX_ASSIGN(t.resolved, app.texture(app.extent));
    if (!s.visualize && !t.packed)
    {
        const VkExtent2D half{(app.extent.width + 1) / 2, (app.extent.height + 1) / 2};
        EX_ASSIGN(t.packed, app.texture(half));
        EX_ASSIGN(t.farLayer, app.texture(half));
        EX_ASSIGN(t.nearLayer, app.texture(half));
    }

    const std::array<vec4, 3> params{
        vec4(1.f / effect.focus, .0005f * s.pupil * focalPixels, s.radius * app.extent.height / 1080.f, s.highlights),
        vec4(1.f / nearPlane, 1.f / farPlane, float(t.motionDepth), float(s.hexagonal)),
        vec4(0, 0, float(s.visualize), 1)};
    const bool ibl = display.cube && !s.visualize;
    auto* source = display.textures[0];
    app.sampleTogether({source, t.camera});
    Inputs inputs{.textures = {source, t.camera, ibl ? display.textures[2] : nullptr},
                  .cube = ibl ? display.cube : nullptr};
    EX_ASSIGN(inputs.constants, app.writeUniforms(params.data(), sizeof(params)));
    if (!s.visualize)
    {
        EX_TRY(app.begin({t.packed}));
        auto filtered = app.fullscreen(ibl ? "BistroSceneIBLDofPrefilter.frag" : "BistroSceneDofPrefilter.frag",
                                       inputs, sky);
        app.end();
        if (!filtered)
            return filtered;

        app.sample(t.packed);
        EX_TRY(app.begin({t.farLayer, t.nearLayer}));
        auto gathered = app.fullscreen("BistroBokeh.frag", {.textures = {t.packed}, .constants = inputs.constants});
        app.end();
        if (!gathered)
            return gathered;
        app.sampleTogether({t.farLayer, t.nearLayer});
    }

    // The CoC view returns before sampling the layers, but still needs valid descriptors.
    inputs.textures[3] = s.visualize ? source : t.nearLayer;
    inputs.textures[4] = s.visualize ? source : t.farLayer;
    EX_TRY(app.begin({t.resolved}));
    auto resolved = app.fullscreen(ibl ? "BistroSceneIBLDofResolve.frag" : "BistroSceneDofResolve.frag", inputs, sky);
    app.end();
    if (!resolved)
        return resolved;
    app.sample(t.resolved);

    // The sky is now part of the resolved color. Keep exposure and TAA metadata.
    display.textures[0] = t.resolved;
    display.textures[2] = nullptr;
    display.cube = nullptr;
    return {};
}
