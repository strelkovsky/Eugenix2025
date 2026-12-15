#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"
#ifndef INSPECT
#include "BistroLighting.glsl"
#endif

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 radiance;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
    {
        // The composite pass adds sky after bloom.
        radiance = vec4(0);
        return;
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
    radiance = vec4(value, 1);
#else
    vec3 world = worldPosition(uv, z);
    vec3 v = normalize(eye.xyz - world);
    radiance = shadeBistro(world, v, g, n, base, rm, emissive, flags);
#endif
}
