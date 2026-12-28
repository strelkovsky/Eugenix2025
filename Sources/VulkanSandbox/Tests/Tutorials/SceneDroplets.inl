// The lens is in display space. Keep it out of temporal history and exposure metering.
struct RainDroplets
{
    struct Settings
    {
        bool enabled{};
        float density = .72f, refraction = 1.f;
    } settings;

    Texture* resolved{};
};

bool dropletsActive(const RainDroplets& drops) const
{
    return drops.settings.enabled && drops.settings.density > 0.f && weather.rain > 0.f;
}

Result<> resolveDroplets(RasterLesson& app, RainDroplets& drops, Inputs& display, const Push& sky) const
{
    const auto& s = drops.settings;
    if (!(s.density >= 0.f && s.density <= 1.f && s.refraction >= 0.f && s.refraction <= 2.f))
        return fail(ErrorKind::InvalidState, "Invalid lens droplet density or refraction");
    if (!dropletsActive(drops))
        return {};

    const float coverage = s.density * weather.rain;
    if (!drops.resolved)
    {
        EX_ASSIGN(drops.resolved, app.texture(app.extent));
        std::printf("glTF droplets | density %.3f | refraction %.3f | coverage %.3f | display %ux%u\n",
                    s.density, s.refraction, coverage, app.extent.width, app.extent.height);
    }

    // Focus and shutter passes can already have composited the sky. Otherwise
    // use the same sky, clouds and camera transform as the presentation pass.
    app.sample(display.textures[0]);
    Inputs inputs{.textures = {display.textures[0], nullptr, display.textures[2]}, .cube = display.cube};
    const vec4 lens(weather.seconds, coverage, s.refraction, 1.f);
    EX_ASSIGN(inputs.constants, app.writeUniforms(&lens, sizeof(lens)));
    app.begin({drops.resolved});
    auto drawn = app.fullscreen(display.cube ? "BistroSceneIBLDroplets.frag" : "BistroSceneDroplets.frag",
                                inputs, sky);
    app.end();
    if (!drawn)
        return drawn;
    app.sample(drops.resolved);
    display.textures[0] = drops.resolved;
    return {};
}
