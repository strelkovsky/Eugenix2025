// Included by SceneRenderer. The first octave resolves the same HDR sky as
// presentation. The rest of the pyramid and the lens pass share Bistro shaders.
struct Bloom
{
    struct Settings
    {
        bool enabled{}, lens{}, preview{};
        float strength = .085f, threshold = .95f, knee = .5f, radius = 1.f;
        float streaks = .045f, ghosts = .012f;

        bool useLens() const { return lens && (streaks > 0.f || ghosts > 0.f); }
        bool active() const { return enabled && (strength > 0.f || useLens() || preview); }
    } settings;

    struct Targets
    {
        std::array<Texture*, 6> levels{};
        Texture* lens{};
    } targets;

    Buffer* neutral{};
};

static Result<> applyBloom(RasterLesson& app, Bloom& bloom, Inputs& display, const Push& sky)
{
    const auto& s = bloom.settings;
    if (!s.active())
        return {};
    if (!(s.strength >= 0.f && s.strength <= .5f && s.threshold >= 0.f && s.threshold <= 8.f &&
          s.knee >= 0.f && s.knee <= 1.f && s.radius >= .5f && s.radius <= 2.f &&
          s.streaks >= 0.f && s.streaks <= .5f && s.ghosts >= 0.f && s.ghosts <= .25f))
        return fail(ErrorKind::InvalidState, "Invalid bloom or lens settings");

    auto& levels = bloom.targets.levels;
    auto& lens = bloom.targets.lens;
    if (!levels.front())
    {
        auto size = app.extent;
        for (auto& level : levels)
        {
            size = {(size.width + 1) / 2, (size.height + 1) / 2};
            EX_ASSIGN(level, app.texture(size));
        }
    }
    if (s.useLens() && !lens)
        EX_ASSIGN(lens, app.texture(levels[1]->extent));

    // The shared shaders statically reference binding 2 even for manual exposure.
    if (!display.instances && !bloom.neutral)
    {
        const vec4 neutral(1, 0, 0, 0);
        EX_ASSIGN(bloom.neutral, app.storage(sizeof(neutral), &neutral));
    }
    auto* meter = display.instances ? display.instances : bloom.neutral;
    const float exposure = display.instances ? 0.f : sky.params.x;

    const auto pass = [&](const char* shader, Texture* target, Inputs inputs, vec4 params,
                          Blend blend = Blend::Opaque) -> Result<>
    {
        if (inputs.instances)
            inputs.storageAccess[1] = PassInspector::Access::Input;
        EX_ASSIGN(inputs.constants, app.writeUniforms(&params, sizeof(params)));
        app.begin({target}, nullptr, blend == Blend::Alpha);
        auto draw = app.fullscreen(shader, inputs, sky, blend);
        app.end();
        if (!draw)
            return draw;
        app.sample(target);
        return {};
    };

    app.sample(display.textures[0]);
    Inputs first{.instances = meter, .textures = {display.textures[0], nullptr, display.textures[2]},
                 .cube = display.cube};
    EX_TRY(pass(display.cube ? "BistroSceneIBLBloom.frag" : "BistroSceneBloom.frag",
                levels[0], first, {s.threshold, s.knee, exposure, 1.f}));
    for (size_t i = 1; i < levels.size(); ++i)
        EX_TRY(pass("BistroBloomDown.frag", levels[i], {.instances = meter, .textures = {levels[i - 1]}},
                    {0, 0, exposure, 0}));

    // Blend into the existing finer levels. Preserve level zero for streaks.
    for (size_t i = levels.size() - 1; i > 1; --i)
        EX_TRY(pass("BistroBloomUp.frag", levels[i - 1], {.textures = {levels[i]}},
                    {s.radius, .78f, 0, 0}, Blend::Alpha));

    if (s.useLens())
    {
        const float aspect = float(app.extent.width) / app.extent.height;
        EX_TRY(pass("BistroLens.frag", lens, {.instances = meter, .textures = {levels[0], levels[1], levels[3]}},
                    {s.streaks, s.ghosts, exposure, aspect}));
    }

    display.textures[3] = levels[0];
    display.textures[4] = levels[1];
    display.textures[5] = s.useLens() ? lens : levels[0];
    const vec4 composite(s.strength, float(s.useLens()), float(s.preview), 0);
    EX_ASSIGN(display.constants, app.writeUniforms(&composite, sizeof(composite)));
    return {};
}
