#version 460
#include "BistroWind.glsl"

layout(std140, binding = 0) uniform MotionFrame
{
    mat4 reprojection; // Current stable (ndc.xy, 1, 1/viewDepth) to previous clip / viewDepth.
    vec4 planes;       // Near, far, valid history, stationary camera.
    mat4 inverseVP;    // Jittered Vulkan depth to current world.
    mat4 previousVP;   // Stable camera, applied to displacement vectors only.
    vec4 wind;
    vec4 previousWind;
    vec4 jitter;
};
layout(binding = 5) uniform sampler2D depthMap;
layout(binding = 6) uniform sampler2D emissionMetal;

// XY = previous minus current in render pixels (positive Y up).
// Z = signed current view depth (negative for dynamic objects, zero for sky).
// W = expected previous view depth (zero for sky, -1 for invalid history).
layout(location = 0) out vec4 motion;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 size = vec2(textureSize(depthMap, 0));
    float z = texelFetch(depthMap, pixel, 0).r;
    bool sky = z >= 1.0;
    float invDepth = mix(1.0 / planes.x, 1.0 / planes.y, z);
    float depth = sky ? 0.0 : 1.0 / invDepth;

    // Bit 6 is the foliage flag from storeSurface, including the forward MRT path.
    bool moving = wind.z > 0.0 && !sky &&
                  (uint(round(texelFetch(emissionMetal, pixel, 0).a * 255.0)) & 64u) != 0u;
    motion = vec4(0, 0, moving ? -depth : depth, -1);
    if (planes.z == 0.0)
        return;
    if (planes.w != 0.0 && !moving)
    {
        motion.w = depth;
        return;
    }

    // The depth sample belongs to an offset ray on the stable grid. Use that
    // ray for both ends of the velocity, and raster NDC for the jittered inverse.
    vec2 raster = gl_FragCoord.xy * (2.0 / size) - 1.0;
    vec2 ndc = raster - 2.0 * jitter.xy;
    vec4 old = reprojection * vec4(ndc, 1, sky ? 0.0 : invDepth);
    if (moving)
    {
        vec4 h = inverseVP * vec4(raster, z, 1);
        vec3 world = h.xyz / h.w;
        // Approximate the rest point. Difference the two fields at that same
        // point so inversion error cannot generate motion on a paused frame.
        vec3 rest = world - windOffset(world, wind);
        rest = world - windOffset(rest, wind);
        vec3 delta = windOffset(rest, previousWind) - windOffset(rest, wind);
        old += previousVP * vec4(delta * invDepth, 0);
    }
    if (old.w <= 0.0 || (!sky && abs(old.z) > old.w))
        return;

    vec2 prev = old.xy / old.w;
    if (any(greaterThan(abs(prev), vec2(1))))
        return;
    motion.xy = (prev - ndc) * (.5 * size);
    motion.w = depth * old.w;
}
