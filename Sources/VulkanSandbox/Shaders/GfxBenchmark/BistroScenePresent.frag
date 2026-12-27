#version 460
#include "BistroToneMap.glsl"

layout(binding = 5) uniform sampler2D hdr;
#ifdef GLTF_TAA
layout(binding = 6) uniform sampler2D taaMetadata;
#endif
#ifdef GLTF_IBL
#include "BistroAtmosphere.glsl"
layout(binding = 7) uniform sampler2D cloudLayer;
layout(binding = 11) uniform samplerCube environment;
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(push_constant) uniform Display
{
    mat4 model;
    vec4 tint, params;
    ivec4 mode;
} display;

#ifdef GLTF_TAA
// Work in display-linear colour after tone mapping. Neither this detail
// nor the environment background is fed back to the temporal filter.
vec3 sharpen(ivec2 pixel, vec3 center, float coverage, float trust)
{
    const ivec2 offsets[4] = ivec2[](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    ivec2 last = textureSize(hdr, 0) - 1;
    vec3 lo = center, hi = center, sum = vec3(0);
    float solid = coverage;
    for (int i = 0; i < 4; ++i)
    {
        vec4 tap = texelFetch(hdr, clamp(pixel + offsets[i], ivec2(0), last), 0);
        solid = min(solid, tap.a);
        vec3 rgb = toneMap(tap.rgb, uv, display.params.x);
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
#ifdef GLTF_IBL
    vec2 ndc = vec2(uv.x, 1.0 - uv.y) * 2.0 - 1.0;
    vec3 ray = (display.model * vec4(ndc, 1, 1)).xyz;
    vec3 sky = textureLod(environment, ray, display.params.z).rgb * display.params.y;
    float transmission = 1.0;
    if (display.mode.w != 0)
    {
        vec4 layer = textureLod(cloudLayer, st, 0);
        transmission = layer.a;
        sky = sky * transmission + layer.rgb * display.params.y;
    }
    if (display.mode.z != 0)
    {
        // The inverse view already rotates into the canonical environment.
        vec3 sun = display.tint.xyz;
        float radius = display.tint.w;
        float distanceToSun = length(normalize(ray) - sun);
        float edge = max(.5 * fwidth(distanceToSun), 1e-5);
        float disc = 1.0 - smoothstep(radius - edge, radius + edge, distanceToSun);
        disc *= transmission * smoothstep(.008, .06, transmission);
        sky += attenuatedSun(vec3(8.7, 6.75, 4.65), sun.y) * (6.0 * disc);
    }
#else
    vec3 sky = mix(vec3(.12, .31, .68), vec3(1.7, 1.42, 1.15), smoothstep(.02, .55, uv.y));
#endif
    vec3 radiance = scene.rgb + (1.0 - scene.a) * sky;
    vec3 rgb = toneMap(radiance, uv, display.params.x);
#ifdef GLTF_TAA
    if (display.params.w > 0.0 && scene.a >= .999)
        rgb = sharpen(pixel, rgb, scene.a, texelFetch(taaMetadata, pixel, 0).g);
#endif
    color = vec4(rgb, 1.0);
}
