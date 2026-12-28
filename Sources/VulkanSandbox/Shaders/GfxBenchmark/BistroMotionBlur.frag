#version 460
#include "BistroShutter.glsl"
#include "BistroToneMap.glsl"

layout(binding = 5) uniform sampler2D hdr;
layout(binding = 6) uniform sampler2D motion;
#ifdef GLTF_BLUR
#include "BistroSceneRadiance.glsl"
layout(binding = 8) uniform sampler2D neighbors;
#else
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
layout(binding = 7) uniform sampler2D neighbors;
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

vec3 radiance(vec4 tap, vec2 st)
{
#ifdef GLTF_BLUR
    if (tap.a < 1.0)
        return sceneRadiance(tap, st, vec2(st.x, 1.0 - st.y));
#endif
    return tap.rgb;
}

float depthOf(float z)
{
    return z == 0.0 ? 65504.0 : abs(z);
}

vec3 integrate(ivec2 pixel, vec3 sharp)
{
    ivec2 at = min(pixel / 4, textureSize(neighbors, 0) - 1);
    vec4 fastest = texelFetch(neighbors, at, 0);
#ifdef GLTF_BLUR
    // NeighborMax always includes this pixel's own tile.
    if (fastest.w < .25)
        return sharp;
#endif
    vec4 center = readVelocity(motion, pixel);
    if (center.w < 0.0)
        return sharp;

    vec2 own = halfTrail(center);
    float radius = length(own);
    float depth = depthOf(center.z);
    float limit = .02 + depth * .025;
    // A nearer moving object can cover this pixel even if the camera is stationary.
    bool crossing = depthOf(fastest.z) + limit < depth && fastest.w > .25;
    if (radius < .5 && !crossing)
        return sharp;

    ivec2 size = textureSize(hdr, 0);
    vec2 invSize = 1.0 / vec2(size);
    vec4 sum = vec4(sharp, 1);
    int pairs = int(min(ceil(radius), shutter.w));
    if (radius >= .5)
    {
        // Integrate a centered shutter. Nearer surfaces are handled by the coverage pass below.
        // At the moving silhouette, allow the visible background to fill uncovered time.
        for (int i = -pairs; i <= pairs; ++i)
        {
            if (i == 0)
                continue;
            vec2 delta = own * (float(i) / (float(pairs) + .5));
            vec2 pos = gl_FragCoord.xy + delta;
            ivec2 q = ivec2(floor(pos));
            if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size)))
                continue;
            vec4 tap = readVelocity(motion, q);
            if (tap.w < 0.0)
                continue;
            float dz = depth - depthOf(tap.z);
            float weight = 1.0 - smoothstep(0.0, limit, dz);
            sum += vec4(radiance(textureLod(hdr, pos * invSize, 0.0), pos * invSize), 1) * weight;
        }
    }
    vec3 surface = sum.rgb / sum.a;
    if (!crossing)
        return surface;

    // Gather only foreground samples whose own segment crosses the destination pixel.
    // A stationary foreground cannot bleed into a fast-moving background.
    int n = int(min(ceil(sqrt(fastest.w)), shutter.w));
    vec4 foreground = vec4(0);
    for (int i = -n; i <= n; ++i)
    {
        if (i == 0)
            continue;
        vec2 delta = fastest.xy * (float(i) / (float(n) + .5));
        ivec2 q = ivec2(floor(gl_FragCoord.xy + delta));
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size)))
            continue;
        vec4 tap = readVelocity(motion, q);
        if (depthOf(tap.z) + limit >= depth)
            continue;
        vec2 v = halfTrail(tap);
        if (dot(v, v) < .25)
            continue;
        float t = clamp(dot(delta, v) / dot(v, v), -1.0, 1.0);
        float weight = 1.0 - smoothstep(.5, 1.0, length(delta - t * v));
        foreground += vec4(radiance(texelFetch(hdr, q, 0), (vec2(q) + .5) * invSize), 1) * weight;
    }
    return surface + (foreground.rgb - surface * foreground.a) / float(2 * n + 1);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
#ifdef GLTF_BLUR
    if (display.mode.x != 0)
    {
        vec2 trail = display.mode.x == 1 ? halfTrail(readVelocity(motion, pixel)) :
                     texelFetch(neighbors, pixel / (display.mode.x == 2 ? 8 : 4), 0).xy;
        float speed = length(trail);
        vec2 direction = trail / max(speed, .001);
        color = vec4(vec3(.5 + .5 * direction, 1.0) * clamp(speed / shutter.z, 0.0, 1.0), 1);
        return;
    }
#endif
    vec3 linear = integrate(pixel, radiance(texelFetch(hdr, pixel, 0), uv));
#ifdef GLTF_BLUR
    color = vec4(linear, 1);
#else
    float exposure = display.z > 0.0 ? metering.x : display.y;
    color = vec4(display.x > 0.0 ? linear : toneMap(linear, uv, exposure), 1);
#endif
}
