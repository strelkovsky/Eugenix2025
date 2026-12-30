// Included by SceneRenderer. The raster attachment is shared with TAA, SSR and GTAO.
struct MotionBlur
{
    enum class View { Scene, Velocity, Tiles, Neighbors };
    struct Settings
    {
        Bistro::MotionBlur shutter{.enabled = false};
        View view = View::Scene;

        bool diagnostic() const { return shutter.enabled && view != View::Scene; }
        bool active() const { return shutter.enabled && (shutter.angle > 0.f || diagnostic()); }
    } settings;

    MotionStream transforms;
    struct Targets
    {
        Texture *motion{}, *source{}, *tiles{}, *neighbors{}, *resolved{};
        mat4 previousVP{0.f}, previousSky{1.f}, skyToPrevious{1.f};
        vec2 jitter{}, correction{};
        const MotionStream* stream{};
        uint64_t revision{};
        bool ready{};
    } targets;

    void resetHistory() { targets.stream = nullptr; }

    void advance(const SceneView& view, const InstancedScene& scene, const MotionStream& stream,
                 const mat4& rasterVP, vec2 jitter, bool valid)
    {
        auto& t = targets;
        const auto sky = view.stableVP * translate(mat4(1.f), view.eye);
        t.ready = valid && t.stream == &stream && t.revision == scene.staticRevision;
        t.skyToPrevious = t.ready ? t.previousSky * inverse(sky) : mat4(1.f);
        t.correction = jitter - t.jitter;
        t.jitter = jitter;
        t.previousVP = rasterVP;
        t.previousSky = sky;
        t.stream = &stream;
        t.revision = scene.staticRevision;
    }
};

static Status resolveMotionBlur(RasterLesson& app, MotionBlur& blur, Inputs& display, Push sky)
{
    auto& t = blur.targets;
    const auto& s = blur.settings.shutter;
    if (!t.source || !(s.angle >= 0.f && s.angle <= 360.f && s.radius >= 1.f && s.radius <= 16.f &&
                       s.pairs >= 2 && s.pairs <= 12))
        return fail(ErrorKind::InvalidState, "Invalid motion blur settings or missing velocity");

    const bool debug = blur.settings.diagnostic();
    if (!t.ready && !debug)
        return {};

    const auto extent = app.extent;
    if (!t.resolved)
    {
        EX_ASSIGN(t.tiles, app.texture({(extent.width + 7) / 8, (extent.height + 7) / 8}));
        EX_ASSIGN(t.neighbors, app.texture({(extent.width + 3) / 4, (extent.height + 3) / 4}));
        EX_ASSIGN(t.resolved, app.texture(extent));
        std::printf("glTF motion blur | angle %.1f | radius %.1f | pairs %d | tiles %ux%u | neighbors %ux%u\n",
                    s.angle, s.radius, s.pairs, t.tiles->extent.width, t.tiles->extent.height,
                    t.neighbors->extent.width, t.neighbors->extent.height);
    }

    struct Frame
    {
        vec4 shutter, raster;
        mat4 skyToPrevious;
    };
    const Frame frame{{t.ready ? s.angle / 720.f : 0.f, 1.f, s.radius, float(s.pairs)},
                      {t.correction, 1.f / extent.width, 1.f / extent.height}, t.skyToPrevious};
    DynamicUniformSlice constants;
    EX_ASSIGN(constants, app.writeUniforms(&frame, sizeof(frame)));
    const auto pass = [&](const char* shader, Texture* target, Inputs inputs) -> Status
    {
        inputs.constants = constants;
        EX_TRY(app.begin({target}));
        auto result = app.fullscreen(shader, inputs, sky);
        app.end();
        if (!result)
            return result;
        app.sample(target);
        return {};
    };

    using View = MotionBlur::View;
    const auto view = blur.settings.view;
    app.sampleTogether({display.textures[0], t.source});
    auto* field = t.source;
    if (view != View::Velocity)
    {
        EX_TRY(pass("BistroSceneMotionTiles.frag", t.tiles, {.textures = {t.source}}));
        field = t.tiles;
        if (view != View::Tiles)
        {
            EX_TRY(pass("BistroMotionNeighbors.frag", t.neighbors, {.textures = {t.tiles}}));
            field = t.neighbors;
        }
    }

    sky.mode.x = int(view);
    const bool ibl = display.cube && !debug;
    Inputs inputs{.textures = {display.textures[0], t.source, ibl ? display.textures[2] : nullptr, field},
                  .cube = ibl ? display.cube : nullptr};
    EX_TRY(pass(ibl ? "BistroSceneIBLMotionBlur.frag" : "BistroSceneMotionBlur.frag", t.resolved, inputs));
    display.textures[0] = t.resolved;
    display.textures[2] = nullptr;
    display.cube = nullptr;
    return {};
}
