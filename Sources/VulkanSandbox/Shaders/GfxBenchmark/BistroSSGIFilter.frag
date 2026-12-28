#version 460
layout(std140, binding = 0) uniform Reprojection
{
#ifdef GLTF_GI_HISTORY
    vec4 temporal;
#else
    mat4 inverseVP;
    mat4 previousVP;
#endif
};
#include "BistroGBuffer.glsl"
layout(binding = 9) uniform sampler2D current;
layout(binding = 10) uniform sampler2D previous;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 filtered;

vec3 normalAt(ivec2 p)
{
    return geometricNormal(uvec2(round(texelFetch(surfaceNormals, p, 0).zw * 255.0)));
}

void main()
{
    ivec2 size = textureSize(current, 0);
    ivec2 full = textureSize(depthMap, 0);
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 center = texelFetch(current, pixel, 0);
    filtered = center;
    if (center.a <= 0.0)
        return;

    ivec2 at = min(ivec2(uv * vec2(full)), full - 1);
    vec3 n = normalAt(at);
    vec3 lo = center.rgb, hi = center.rgb;
    vec4 sum = vec4(0);
#ifdef GLTF_GI_HISTORY
    const int radius = 2;
#else
    const int radius = 1;
#endif
    for (int y = -radius; y <= radius; ++y)
    for (int x = -radius; x <= radius; ++x)
    {
        ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
        vec4 tap = texelFetch(current, p, 0);
        ivec2 q = min(ivec2((vec2(p) + .5) * vec2(full) / vec2(size)), full - 1);
        float dz = abs(tap.a - center.a) / (.025 + .018 * center.a);
        float w = smoothstep(.75, .97, dot(n, normalAt(q))) * (1.0 - smoothstep(.25, 1.0, dz));
#ifdef GLTF_GI_HISTORY
        w *= exp2(-.2 * float(x * x + y * y));
#endif
        if (w > 0.0)
        {
            lo = min(lo, tap.rgb);
            hi = max(hi, tap.rgb);
            sum += vec4(tap.rgb, 1) * w;
        }
    }
    filtered.rgb = sum.rgb / max(sum.a, .001);

#ifdef GLTF_GI_HISTORY
    if (temporal.x <= 0.0)
        return;
    vec4 motion = texelFetch(baseRoughness, at, 0);
    if (motion.z <= 0.0)
        return;
    vec2 pos = vec2(pixel) + motion.xy * vec2(size);
    float expected = motion.z;
    float weight = temporal.x;
#else
    vec2 st = (vec2(at) + .5) / vec2(full);
    vec4 world = inverseVP * vec4(st * 2.0 - 1.0, texelFetch(depthMap, at, 0).r, 1);
    vec4 clip = previousVP * (world / world.w);
    if (clip.w <= 0.0 || any(greaterThan(abs(clip.xyz), vec3(clip.w))))
        return;

    // Reject disoccluded taps individually before interpolating history.
    vec2 pos = vec2(pixel) + (clip.xy / clip.w * .5 + .5 - st) * vec2(size);
    float expected = clip.w;
    float weight = .9;
#endif
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    vec4 history = vec4(0);
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 q = base + ivec2(x, y);
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size)))
            continue;
        vec4 old = texelFetch(previous, q, 0);
        float dz = abs(old.a - expected) / (.012 + .012 * expected);
        float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);
        history += vec4(old.rgb, 1) * w * max(0.0, 1.0 - dz * dz);
    }
    if (history.a > .1)
    {
        vec3 bounded = clamp(history.rgb / history.a, lo - .004, hi + .004);
        filtered.rgb = mix(filtered.rgb, bounded, weight * smoothstep(.1, .7, history.a));
    }
}
