// All deferred paths read the same pixel, including background pixels overwritten every frame.
vec4 resolveBistro(ivec2 pixel, vec2 uv)
{
    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
    {
        // The composite pass adds sky after bloom.
        return vec4(0);
    }

    vec3 base, n, g, emissive;
    vec2 rm, flags;
    float reliefVisibility;
    loadSurface(pixel, base, rm, n, g, emissive, flags, reliefVisibility);
    vec3 world = worldPosition(uv, z);
    float lit = sun.w > .5 ? texelFetch(shadowMap, pixel, 0).r : visibility(world, g);
#ifdef INSPECT
    int view = int(settings.w);
    if (view == 8)
        return vec4(vec3(reliefVisibility), 1);
    if (view == 9 && material.w != 0.0 && ((pixel.x ^ pixel.y) & 1) != int(material.w < 0.0))
        return vec4(.04, .18, .45, 1); // Reconstructed pixels in the raw ray inspector.
    if (view == 10 && lit < 0.0)
        return vec4(1, .2, .05, 1); // No suitable neighbour, history decides.

    vec3 value = view == 1 ? base :
                 view == 2 ? n * 0.5 + 0.5 :
                 view == 3 ? g * 0.5 + 0.5 :
                 view == 4 ? vec3(rm, 0) :
                 view == 5 ? emissive :
                 view == 6 ? vec3(flags, 0) : vec3(lit);
    return vec4(value, 1);
#else
    vec3 v = normalize(eye.xyz - world);
    return shadeBistro(world, g, v, lit * reliefVisibility, n, base, rm, emissive, flags, 1.0);
#endif
}
