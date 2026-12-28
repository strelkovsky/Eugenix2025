// Included by SceneRenderer. Trace against the final opaque depth, including MASK.
static Result<> prepareContacts(RasterLesson& app, ContactShadows& contacts, bool temporalHiZ,
                                bool sharedSurface, float focalPixels)
{
    if (!(contacts.length > 0.f && std::isfinite(contacts.length) && contacts.thickness > 0.f &&
          std::isfinite(contacts.thickness) && contacts.strength >= 0.f && contacts.strength <= 1.f &&
          focalPixels > 0.f && std::isfinite(focalPixels)))
        return fail(ErrorKind::InvalidState, "Invalid contact ray length, thickness, strength or projection");

    auto& t = contacts.targets;
    if (!temporalHiZ && !sharedSurface && !t.depth)
        EX_ASSIGN(t.depth, app.texture(app.color->extent, VK_FORMAT_D32_SFLOAT));
    if (!sharedSurface && !t.normals)
        EX_ASSIGN(t.normals, app.texture(app.color->extent, VK_FORMAT_R8G8B8A8_UNORM));
    if (!t.sunlight)
        EX_ASSIGN(t.sunlight, app.texture(app.color->extent));
    return {};
}

static Result<> resolveContacts(RasterLesson& app, const ContactShadows& contacts, Texture* depth,
                                Texture* normals, float focalPixels, const TemporalAA* taa, Params p)
{
    auto* sunlight = contacts.targets.sunlight;
    app.sampleTogether({depth, normals, sunlight});
    // Only animate the sampling pattern when the HDR result will be accumulated.
    const float phase = taa ? float(taa->targets.frames % 8) * .125f : 0.f;
    p.settings = {contacts.length, contacts.strength, phase, 2.f * focalPixels};
    p.material = {0.f, 0.f, contacts.thickness, float(contacts.show)};
    Inputs resolve{.textures = {nullptr, normals, nullptr, depth, sunlight}};
    EX_ASSIGN(resolve.constants, app.writeUniforms(&p, sizeof(p)));
    return blendLighting(app, "BistroGltfContactResolve.frag", resolve, contacts.show);
}
