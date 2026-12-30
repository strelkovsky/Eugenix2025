// The same sheared projection is used for surface exposure and falling drops.
// Normalized viewer coordinates cover a 12-unit square around the subject.
static constexpr uint32_t shelterTile = 1024;

static mat4 rainProjection()
{
    mat4 vp(0.f);
    vp[0][0] = vp[2][1] = 1.f / 6.f;
    vp[1][0] = .115f / 6.f;
    vp[1][1] = -.04f / 6.f;
    vp[1][2] = -1.f / 12.f;
    vp[3][2] = .5f;
    vp[3][3] = 1.f;
    return vp;
}

void applyWeather(Params& p, bool capture) const
{
    if (!weather.active())
        return;

    p.rainVP = rainProjection();
    // Cache the wet film in probes, never the transient ripple phase.
    p.weather = {weather.wetness, 0.f, capture ? 0.f : weather.seconds, float(shelterTile)};
    p.settings.z = capture ? 0.f : weather.rain;
}

Pass<Params> streaks{{"BistroRain.vert", "BistroGltfRain.frag"}};

Status drawWeather(RasterLesson& app, Texture* depth, Texture* atlas, Texture* lighting,
                     TemporalAA* taa, Texture* motion, Params p, vec2 matter, bool splash)
{
    const auto size = app.result->extent;
    Inputs grains{};
    if (taa && matter.x > 0.f)
    {
        app.sampleTogether({depth, lighting});
        grains.textures = {depth, depth, lighting};
        EX_ASSIGN(grains.constants, app.writeUniforms(&p, sizeof(p)));
    }

    Inputs spray{};
    if (splash)
    {
        Params frame = p;
        frame.settings.w = float(taa != nullptr);
        EX_ASSIGN(spray.constants, app.writeUniforms(&frame, sizeof(frame)));
        spray.textures[1] = taa ? motion : lighting;
    }

    if (taa)
    {
        // Keep grains and rain streaks out of temporal history. Recycle the
        // opaque target at native resolution, otherwise use a display-size copy.
        auto* source = app.result;
        auto* target = app.color;
        if (size.width != target->extent.width || size.height != target->extent.height)
        {
            if (!taa->targets.weatherColor)
                EX_ASSIGN(taa->targets.weatherColor, app.texture(size));
            target = taa->targets.weatherColor;
        }
        source->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        target->transition(app.cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {size.width, size.height, 1};
        ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyRead, .image = source->handle()});
        ResourceEvents::add(app.cmd, {.op = ResourceEvents::Op::CopyWrite, .image = target->handle()});
        vkCmdCopyImage(app.cmd, source->handle(), source->layout, target->handle(), target->layout, 1, &copy);
        app.sample(source);
        app.result = target;
    }
    else
    {
        constexpr auto tests = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        constexpr auto stages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | tests;
        constexpr auto writes = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        app.barrier(stages, writes, stages,
                    writes | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
    }
    EX_TRY(app.begin({app.result}, taa ? nullptr : depth, true));
    Status drawn{};
    if (taa && matter.x > 0.f)
        drawn = drawWaterParticles(app, grains, matter, size, taa->targets.jitter);
    if (drawn && splash)
    {
        // Newest first. Older rings can persist long after every drop landed.
        uint32_t active = 0;
        while (active < uint32_t(p.waterResponse.x) && p.impacts[active].z < .68f)
            ++active;
        Program program{"BistroSplash.vert", "BistroSplash.frag"};
        program.blend = Blend::Premultiplied;
        program.depthWrite = false;
        Push push{};
        push.color = vec4(1.f / size.width, 1.f / size.height, taa ? taa->targets.jitter : vec2(0.f));
        drawn = app.draw(program, spray, push, 6, 128 * active + 32 * uint32_t(p.washSettings.w));
    }
    if (drawn && atlas)
    {
        p.settings = {float(size.width), float(size.height), .22f, float(taa != nullptr)};
        p.weather.y = weather.rain;
        if (taa)
            p.material = vec4(taa->targets.jitter, 0, 0);
        streaks.program.blend = Blend::Add;
        streaks.program.depthWrite = false;
        streaks.params = p;
        app.bindings = {.textures = {atlas, taa ? motion : atlas}};
        app.boundMesh = nullptr;
        app.use(streaks);
        drawn = app.vertices(6, Weather::drops);
    }
    app.end();
    return drawn;
}
