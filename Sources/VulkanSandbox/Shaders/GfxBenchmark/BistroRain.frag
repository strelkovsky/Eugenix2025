#version 460
#include "Bistro.glsl"
#include "BistroRain.glsl"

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
    for (int i = 0; i < lampCount(); ++i)
    {
        vec3 l = lamps[i].xyz - world;
        float d2 = dot(l, l);
        float window = max(0.0, 1.0 - d2 / (lamps[i].w * lamps[i].w));
        light += vec3(1, .56, .24) * (window * window * (i < cafeCount ? 1.2 : 5.0) / (.8 + d2));
    }
    color = vec4(light * (fade * weather.y), 0);
}
