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
    loadSurface(pixel, base, rm, n, g, emissive, flags);
#ifdef INSPECT
    int view = int(settings.w);
    vec3 value = view == 1 ? base :
                 view == 2 ? n * 0.5 + 0.5 :
                 view == 3 ? g * 0.5 + 0.5 :
                 view == 4 ? vec3(rm, 0) :
                 view == 5 ? emissive : vec3(flags, 0);
    return vec4(value, 1);
#else
    vec3 world = worldPosition(uv, z);
    vec3 v = normalize(eye.xyz - world);
    return shadeBistro(world, v, g, n, base, rm, emissive, flags);
#endif
}
