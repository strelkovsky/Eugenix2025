#version 460
#include "Bistro.glsl"
#include "BistroRain.glsl"
#ifdef GLTF_RAIN
#include "BistroLights.glsl"
layout(binding = 6) uniform sampler2D surfaceMotion;
#endif

layout(early_fragment_tests) in;
layout(binding = 5) uniform sampler2D atlas;
layout(location = 0) in vec3 world;
layout(location = 1) in vec2 streak;
layout(location = 2) flat in float strength;
layout(location = 0) out vec4 color;

void main()
{
    float fade = strength * (1.0 - abs(streak.x)) * (1.0 - streak.y * streak.y);
    if (fade <= 0.0 || rainExposure(atlas, world) == 0.0)
        discard;

    vec3 light = night() ? vec3(.13, .185, .3) : vec3(.56, .64, .75);
#ifdef GLTF_RAIN
    // After TAA/TSR the stable display grid can differ from the raster.
    // Motion.w contains signed clip W, with zero reserved for uncovered sky.
    if (settings.w > 0.0)
    {
        vec2 st = gl_FragCoord.xy / settings.xy + material.xy;
        ivec2 size = textureSize(surfaceMotion, 0);
        ivec2 pixel = clamp(ivec2(st * vec2(size)), ivec2(0), size - 1);
        float depth = abs(texelFetch(surfaceMotion, pixel, 0).w);
        if (depth > 0.0 && gl_FragCoord.w * depth <= 1.0)
            discard;
    }
    for (int i = 0; i < lamps.length(); i += 3)
    {
        vec4 source = lamps[i];
        if (source.w <= 0.0)
            break;
        vec3 delta = source.xyz - world;
        float d2 = max(dot(delta, delta), 1e-8);
        vec3 incident;
        if (d2 < source.w * source.w &&
            localIrradiance(i, delta * inversesqrt(d2), d2, source.w * source.w, incident))
            light += min(incident * .045, vec3(1.5));
    }
    light *= .42;
#else
    for (int i = 0; i < lampCount(); ++i)
    {
        vec3 l = lamps[i].xyz - world;
        float d2 = dot(l, l);
        float window = max(0.0, 1.0 - d2 / (lamps[i].w * lamps[i].w));
        light += vec3(1, .56, .24) * (window * window * (i < cafeCount ? 1.2 : 5.0) / (.8 + d2));
    }
#endif
    color = vec4(light * (fade * weather.y), 0);
}
