#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"

layout(push_constant) uniform Splash
{
    mat4 unused;
    vec4 viewport;
} pc;
layout(binding = 6) uniform sampler2D surfaceMotion;
layout(location = 0) in vec2 disk;
layout(location = 1) flat in float strength;
layout(location = 0) out vec4 result;

void main()
{
    float r2 = dot(disk, disk);
    if (r2 >= 1.0)
        discard;
    // After TAA there is no display-sized depth attachment. Motion.w
    // stores signed axial depth at the corresponding jittered raster pixel.
    if (settings.w > 0.0)
    {
        vec2 st = gl_FragCoord.xy * pc.viewport.xy + pc.viewport.zw;
        ivec2 size = textureSize(surfaceMotion, 0);
        ivec2 pixel = clamp(ivec2(st * size), ivec2(0), size - 1);
        float depth = abs(texelFetch(surfaceMotion, pixel, 0).w);
        if (depth > 0.0 && gl_FragCoord.w * depth <= 1.0)
            discard;
    }
    float alpha = min(.88, strength * (.39 + .55 * r2)) * (1.0 - smoothstep(.65, 1.0, r2));
    vec2 offset = disk - vec2(-.26, .33);
    vec3 light = vec3(.43, .76, .86) + 1.8 * exp(-12.0 * dot(offset, offset));
    light *= probeFrame.w == 2.0 ? .14 : .55 + .75 * max(sun.y, 0.0);
    result = vec4(light * alpha, alpha);
}
