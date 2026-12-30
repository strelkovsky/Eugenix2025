// The lens is in display space. Keep it out of temporal history and exposure metering.
struct RainDroplets
{
    struct Settings
    {
        bool enabled{};
        float density = .72f, refraction = 1.f;
        float exitDrops = .85f, drainSeconds = 4.f;
    } settings;

    // Camera history, independent of the frame slot and raster scale.
    struct Drainage
    {
        bool immersed{};
        float age = 1.f;
        uint32_t exits{};

        void update(float height, float dt, float duration)
        {
            // Require a real dip, not a few frames oscillating at the plane.
            if (height <= -.002f)
            {
                immersed = true;
                age = 1.f;
            }
            else if (immersed && height >= .002f)
            {
                immersed = false;
                age = 0.f;
                ++exits;
                std::printf("glTF water exit | event %u | drain %.2f s\n", exits, duration);
            }
            else if (age < 1.f)
                age = std::min(1.f, age + dt / duration);
        }
    } drain;

    float clearance = 1.f;
    vec4 port{}; // World up in camera space and tangent of half the vertical FOV.

    void updateLens(const HeightField::Shading& ground, float eyeY, vec4 cameraPort, float dt, bool cut)
    {
        const bool lake = ground.water.y > 0.f && ground.underwaterView == HeightField::Shading::UnderwaterScene;
        if (cut || !lake || settings.exitDrops == 0.f)
            drain = {};

        const float height = eyeY - ground.water.x;
        const bool split = ground.waterlineRadius > 0.f && (ground.waterOptics.x > 0.f || ground.waterOptics.y > 0.f);
        clearance = lake && height < 0.f ? -1.f : 1.f;
        if (lake && split)
            clearance = std::clamp(height / ground.waterlineRadius, -1.f, 1.f);
        port = cameraPort;
        if (lake && settings.exitDrops > 0.f && settings.drainSeconds > 0.f)
            drain.update(height, dt, settings.drainSeconds);
    }

    Texture* resolved{};
};

bool dropletsActive(const RainDroplets& drops) const
{
    const bool rain = drops.settings.enabled && drops.settings.density > 0.f && weather.rain > 0.f;
    return drops.clearance > 0.f && (rain || drops.drain.age < 1.f);
}

Status resolveDroplets(RasterLesson& app, RainDroplets& drops, Inputs& display, const Push& sky) const
{
    const auto& s = drops.settings;
    if (!(s.density >= 0.f && s.density <= 1.f && s.refraction >= 0.f && s.refraction <= 2.f))
        return fail(ErrorKind::InvalidState, "Invalid lens droplet density or refraction");
    if (!(s.exitDrops >= 0.f && s.exitDrops <= 1.f && s.drainSeconds >= .25f && s.drainSeconds <= 15.f))
        return fail(ErrorKind::InvalidState, "Invalid water exit droplets or drainage time");

    if (!dropletsActive(drops))
        return {};

    const float rainCoverage = s.enabled ? s.density * weather.rain : 0.f;
    if (!drops.resolved)
    {
        EX_ASSIGN(drops.resolved, app.texture(app.extent));
        std::printf("glTF droplets | density %.3f | refraction %.3f | coverage %.3f | display %ux%u\n",
                    s.density, s.refraction, rainCoverage, app.extent.width, app.extent.height);
    }

    // Focus and shutter passes can already have composited the sky. Otherwise
    // use the same sky, clouds and camera transform as the presentation pass.
    app.sample(display.textures[0]);
    Inputs inputs{.textures = {display.textures[0], nullptr, display.textures[2]}, .cube = display.cube};
    struct DropletFrame
    {
        vec4 lens, drainage, port;
    } frame{{weather.seconds, rainCoverage, s.refraction, 1.f},
            {drops.drain.age, s.exitDrops, float(drops.drain.exits % 1024), drops.clearance},
            drops.port};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&frame, sizeof(frame)));
    EX_TRY(app.begin({drops.resolved}));
    auto drawn = app.fullscreen(display.cube ? "BistroSceneIBLDroplets.frag" : "BistroSceneDroplets.frag",
                                inputs, sky);
    app.end();
    if (!drawn)
        return drawn;
    app.sample(drops.resolved);
    display.textures[0] = drops.resolved;
    return {};
}
