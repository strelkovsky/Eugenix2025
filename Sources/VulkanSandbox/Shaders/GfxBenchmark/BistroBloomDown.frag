#version 460

layout(std140, binding = 0) uniform Bloom
{
    vec4 bloomParams; // Threshold, knee fraction, exposure (zero for automatic), first level.
};
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
#ifdef GLTF_PREFILTER
layout(binding = 5) uniform sampler2D hdr;
#include "BistroSceneRadiance.glsl"
#else
layout(binding = 5) uniform sampler2D source;
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

vec3 tap(vec2 offset)
{
#ifdef GLTF_PREFILTER
    vec2 st = uv + offset / textureSize(hdr, 0);
    return sceneRadiance(texture(hdr, st), st, vec2(st.x, 1.0 - st.y));
#else
    return texture(source, uv + offset / textureSize(source, 0)).rgb;
#endif
}

void main()
{
#ifdef GLTF_PREFILTER
    // Resolve the sky and partial coverage at each source pixel before averaging.
    vec3 light = .25 * (tap(vec2(-.5, -.5)) + tap(vec2(.5, -.5)) +
                        tap(vec2(-.5, .5)) + tap(vec2(.5, .5)));
#else
    // Four overlapping 2x2 boxes and a central box. The weights sum to one.
    vec3 corners = tap(vec2(-2, -2)) + tap(vec2(2, -2)) + tap(vec2(-2, 2)) + tap(vec2(2, 2));
    vec3 sides = tap(vec2(-2, 0)) + tap(vec2(2, 0)) + tap(vec2(0, -2)) + tap(vec2(0, 2));
    vec3 inner = tap(vec2(-1, -1)) + tap(vec2(1, -1)) + tap(vec2(-1, 1)) + tap(vec2(1, 1));
    vec3 light = (corners + 2.0 * sides + 4.0 * (inner + tap(vec2(0)))) / 32.0;
#endif
    if (bloomParams.w > 0.0)
    {
        // Threshold in exposed units, but keep the result in scene-linear HDR for TAA.
        float exposure = bloomParams.z > 0.0 ? bloomParams.z : metering.x;
        float peak = max(light.r, max(light.g, light.b)) * exposure;
        float knee = max(bloomParams.x * bloomParams.y, .0001);
        float soft = clamp(peak - bloomParams.x + knee, 0.0, 2.0 * knee);
        soft = soft * soft / (4.0 * knee);
        light *= max(soft, peak - bloomParams.x) / max(peak, .0001);
    }
    color = vec4(light, 1);
}
