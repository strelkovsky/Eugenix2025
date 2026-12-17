// Three RGBA8 UNORM attachments. Depth is shared with the visibility and atmosphere passes.
vec2 octEncode(vec3 n)
{
    vec2 p = n.xy / max(dot(abs(n), vec3(1)), 1e-12);
    if (n.z < 0.0)
        p = (1.0 - abs(p.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(p, vec2(0)));
    return p * 0.5 + 0.5;
}

vec3 octDecode(vec2 p)
{
    p = p * 2.0 - 1.0;
    vec3 n = vec3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(p.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(p, vec2(0)));
    return normalize(n);
}

#ifdef GBUFFER
layout(location = 0) out vec4 baseRoughness;
layout(location = 1) out vec4 surfaceNormals;
layout(location = 2) out vec4 emissionMetal;

void storeSurface(vec3 base, vec2 rm, vec3 n, vec3 g, vec3 emissive, vec2 flags)
{
    // Keep ten bits per component for reflections. Shadow bias only needs six.
    // Even divisors preserve zero exactly on axis-aligned facades and window panes.
    uvec2 shading = uvec2(round(octEncode(n) * 1022.0));
    uvec2 geometric = uvec2(round(octEncode(g) * 62.0));
    uvec2 high = (geometric << 2) | (shading >> 8);
    uint bits = uint(round(rm.y * 63.0)) | (uint(flags.x) << 6) | (uint(flags.y) << 7);
    baseRoughness = vec4(sqrt(base), rm.x);
    surfaceNormals = vec4(shading & 255u, high) / 255.0;
    emissionMetal = vec4(sqrt(emissive), float(bits) / 255.0);
}
#else
#ifdef GTAO_POST
layout(binding = 13) uniform sampler2D surfaces[4]; // Three G-buffer targets and the BRDF LUT.
#else
layout(binding = 5) uniform sampler2D baseRoughness;
layout(binding = 6) uniform sampler2D surfaceNormals;
#ifndef SSR_FILTER
layout(binding = 7) uniform sampler2D emissionMetal;
#endif
layout(binding = 8) uniform sampler2D depthMap;
#endif

vec3 geometricNormal(uvec2 high)
{
    return octDecode(vec2(high >> 2) / 62.0);
}

vec2 shadingOct(uvec4 b)
{
    return vec2(b.xy | ((b.zw & 3u) << 8)) / 1022.0;
}

#ifndef SSR_FILTER
void loadSurface(ivec2 pixel, out vec3 base, out vec2 rm, out vec3 n, out vec3 g,
                 out vec3 emissive, out vec2 flags)
{
#ifdef GTAO_POST
    vec4 a = texelFetch(surfaces[0], pixel, 0);
    uvec4 b = uvec4(round(texelFetch(surfaces[1], pixel, 0) * 255.0));
    vec4 c = texelFetch(surfaces[2], pixel, 0);
#else
    vec4 a = texelFetch(baseRoughness, pixel, 0);
    uvec4 b = uvec4(round(texelFetch(surfaceNormals, pixel, 0) * 255.0));
    vec4 c = texelFetch(emissionMetal, pixel, 0);
#endif
    uint bits = uint(round(c.a * 255.0));
    base = a.rgb * a.rgb;
    emissive = c.rgb * c.rgb;
    rm = vec2(a.a, float(bits & 63u) / 63.0);
    flags = vec2((bits >> 6) & 1u, bits >> 7);
    n = octDecode(shadingOct(b));
    g = geometricNormal(b.zw);
}
#endif
#endif
