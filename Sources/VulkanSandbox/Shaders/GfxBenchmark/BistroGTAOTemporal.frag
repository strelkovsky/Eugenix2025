#version 460
layout(std140, binding = 0) uniform Reprojection
{
#ifdef GLTF_AO_HISTORY
    vec4 temporal; // Maximum history weight, already limited after cuts.
#else
    mat4 inverseVP;
    mat4 previousVP;
#endif
};
#include "BistroGBuffer.glsl"
layout(binding = 9) uniform sampler2D current;
layout(binding = 10) uniform sampler2D previous;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

float accumulate(ivec2 pixel, vec4 center)
{
    ivec2 size = textureSize(current, 0);
    ivec2 full = textureSize(depthMap, 0);
    ivec2 at = min(ivec2(uv * vec2(full)), full - 1);
#ifdef GLTF_AO_HISTORY
    // Binding 5 carries the raster-to-raster displacement and expected depth.
    // The AO history follows projection jitter, unlike the stable TAA grid.
    vec4 motion = texelFetch(baseRoughness, at, 0);
    if (temporal.x <= 0.0 || motion.z <= 0.0)
        return center.x;
    vec2 pos = vec2(pixel) + motion.xy * vec2(size);
    float expected = motion.z;
#else
    vec2 st = (vec2(at) + .5) / vec2(full);
    vec4 world = inverseVP * vec4(st * 2.0 - 1.0, texelFetch(depthMap, at, 0).r, 1);
    vec4 clip = previousVP * (world / world.w);
    if (clip.w <= 0.0 || any(greaterThan(abs(clip.xyz), vec3(clip.w))))
        return center.x;

    // Account for the exact full-resolution texel chosen by the half-resolution pass.
    vec2 pos = vec2(pixel) + (clip.xy / clip.w * .5 + .5 - st) * vec2(size);
    float expected = clip.w;
#endif
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    vec3 n = octDecode(center.zw);
    float sum = 0.0, weight = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 tap = base + ivec2(x, y);
        if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, size)))
            continue;
        vec4 old = texelFetch(previous, tap, 0);
        float dz = abs(old.y - expected) / (.008 + .012 * expected);
        if (old.y <= 0.0 || dz >= 1.0 || dot(octDecode(old.zw), n) < .94)
            continue;
        float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);
        w *= 1.0 - dz * dz;
        sum += old.x * w;
        weight += w;
    }
    if (weight < .1)
        return center.x;

    float lo = center.x, hi = center.x;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        ivec2 tap = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
        vec4 sampleAO = texelFetch(current, tap, 0);
        if (abs(sampleAO.y - center.y) > .015 + .025 * center.y || dot(octDecode(sampleAO.zw), n) < .9)
            continue;
        lo = min(lo, sampleAO.x);
        hi = max(hi, sampleAO.x);
    }
    float history = clamp(sum / weight, lo - .02, hi + .02);
#ifdef GLTF_AO_HISTORY
    // A shadow from a moving occluder can disappear on a stationary receiver.
    float change = smoothstep(.07, .35, abs(center.x - history));
    float trust = temporal.x * (1.0 - .75 * change) * smoothstep(.1, .7, weight);
#else
    float trust = .875 * smoothstep(.1, .7, weight);
#endif
    return mix(center.x, history, trust);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    result = texelFetch(current, pixel, 0);
    if (result.y > 0.0)
        result.x = accumulate(pixel, result);
}
