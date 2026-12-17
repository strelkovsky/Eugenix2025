#version 460
#include "Bistro.glsl"
#define SSR_FILTER
#include "BistroGBuffer.glsl"
#include "BistroSSRFilter.glsl"

layout(binding = 7) uniform sampler2D sceneColor;
layout(location = 0) out vec4 resolved;
layout(location = 1) out vec4 receiver;

vec4 filterReflection(ivec2 pixel, vec4 center)
{
    vec4 value = texelFetch(reflections, pixel, 0);
    if (center.x == 0.0 || value.a <= 0.0)
        return vec4(0);

    ivec2 size = textureSize(reflections, 0);
    vec3 normal = octDecode(center.yz);
    vec4 sum = value;
    float weights = 1.0;
    float strength = mix(.18, .8, smoothstep(.1, .42, center.w));
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        if (x == 0 && y == 0)
            continue;
        ivec2 at = pixel + ivec2(x, y);
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            continue;

        vec4 world;
        vec4 tap = receiverAt(at, world);
        float w = surfaceWeight(tap, center.x, normal, center.w);
        vec4 neighbor = texelFetch(reflections, at, 0);
        float delta = neighbor.a - value.a;
        w *= strength * (x * y == 0 ? 1.0 : .5) / (1.0 + 8.0 * delta * delta);
        sum += w * neighbor;
        weights += w;
    }
    return sum / weights;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 world;
    receiver = receiverAt(pixel, world);
    vec4 correction = filterReflection(pixel, receiver);
    vec3 color = texelFetch(sceneColor, pixel, 0).rgb;
    resolved = vec4(max(color + correction.rgb, vec3(0)), correction.a);
}
