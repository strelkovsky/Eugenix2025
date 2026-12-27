#version 460
#include "BistroToneMap.glsl"

layout(binding = 5) uniform sampler2D hdr;
#ifdef GLTF_TAA
layout(binding = 6) uniform sampler2D taaMetadata;
#endif
#include "BistroSceneRadiance.glsl"
#ifdef GLTF_AUTO
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
#endif
#if defined(GLTF_BLOOM) || defined(COLOR_GRADING)
layout(std140, binding = 0) uniform Effects { vec4 glow; }; // Bloom, lens, isolated preview, grade strength.
#endif
#ifdef COLOR_GRADING
#include "BistroColorGrading.glsl"
layout(binding = 13) uniform sampler3D gradeLut;
#endif
#ifdef GLTF_BLOOM
layout(binding = 8) uniform sampler2D highlights;
layout(binding = 9) uniform sampler2D diffuseGlow;
layout(binding = 10) uniform sampler2D lens;

vec3 cameraGlow(vec2 st)
{
    vec3 light = mix(texture(highlights, st).rgb, texture(diffuseGlow, st).rgb, .88);
    light *= 3.0 * glow.x;
    if (glow.y > 0.0)
        light += texture(lens, st).rgb;
    return light;
}
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

#ifdef GLTF_TAA
// Work in display-linear colour after tone mapping. Neither this detail
// nor the environment background is fed back to the temporal filter.
vec3 sharpen(ivec2 pixel, vec3 center, float coverage, float trust, float exposure, vec3 bloom)
{
    const ivec2 offsets[4] = ivec2[](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    ivec2 last = textureSize(hdr, 0) - 1;
    vec3 lo = center, hi = center, sum = vec3(0);
    float solid = coverage;
    for (int i = 0; i < 4; ++i)
    {
        vec4 tap = texelFetch(hdr, clamp(pixel + offsets[i], ivec2(0), last), 0);
        solid = min(solid, tap.a);
        vec3 rgb = toneMap(tap.rgb + bloom, uv, exposure);
        lo = min(lo, rgb);
        hi = max(hi, rgb);
        sum += rgb;
    }

    // Reduce gain on strong edges and freshly uncovered detail. Never sharpen
    // partial coverage against the sky or create new local channel extrema.
    vec3 range = hi - lo;
    float contrast = max(range.x, max(range.y, range.z));
    float gain = display.params.w * (1.0 - .75 * smoothstep(.25, .85, contrast));
    gain *= smoothstep(.97, 1.0, solid) * mix(.3, 1.0, smoothstep(.1, .8, trust));
    vec3 detail = center - .25 * sum;
    return clamp(center + gain * clamp(detail, -.06, .06), lo, hi);
}

#endif

void main()
{
    vec2 st = vec2(uv.x, 1.0 - uv.y);
#ifdef GLTF_TAA
    ivec2 pixel = min(ivec2(st * textureSize(hdr, 0)), textureSize(hdr, 0) - 1);
    if (display.mode.x != 0)
    {
        color = vec4(vec3(texelFetch(taaMetadata, pixel, 0).g), 1.0);
        return;
    }
#endif
    vec4 scene = texture(hdr, st);
    if (display.mode.y != 0)
    {
        color = vec4(scene.rgb, 1.0);
        return;
    }
    vec3 radiance = sceneRadiance(scene, st, uv);
#ifdef GLTF_AUTO
    float exposure = metering.x;
#else
    float exposure = display.params.x;
#endif
    // Use the same low-frequency contribution for every sharpening tap.
    vec3 bloom = vec3(0);
#ifdef GLTF_BLOOM
    bloom = cameraGlow(st);
    if (glow.z > 0.0)
    {
        color = vec4(toneMap(bloom, uv, exposure), 1.0);
        return;
    }
#endif
    vec3 rgb = toneMap(radiance + bloom, uv, exposure);
#ifdef GLTF_TAA
    if (display.params.w > 0.0 && scene.a >= .999)
        rgb = sharpen(pixel, rgb, scene.a, texelFetch(taaMetadata, pixel, 0).g, exposure, bloom);
#endif
#ifdef COLOR_GRADING
    rgb = gradeColor(gradeLut, rgb, glow.w);
#endif
    color = vec4(rgb, 1.0);
}
