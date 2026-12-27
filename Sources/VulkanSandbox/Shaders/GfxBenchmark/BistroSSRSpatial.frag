#version 460
#ifdef SSR_NV
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_NV_cooperative_vector : require
#endif
#include "Bistro.glsl"
#define SSR_FILTER
#include "BistroGBuffer.glsl"
#include "BistroSSRFilter.glsl"
#include "BistroSSRNetwork.glsl"

#ifdef GLTF_SSR
layout(binding = 11) uniform sampler2D motionMap;

// Display forward motion in screen pixels. Hue follows direction, brightness follows speed.
vec3 motionColor(ivec2 pixel)
{
    vec2 velocity = texelFetch(motionMap, pixel, 0).xy * vec2(textureSize(motionMap, 0));
    velocity.x = -velocity.x; // Presentation also flips the render target vertically.
    float speed = length(velocity);
    if (speed < .002)
        return vec3(0);
    float hue = atan(velocity.y, velocity.x);
    vec3 wheel = .5 + .5 * cos(hue + vec3(0, -2.0943951, 2.0943951));
    return wheel * min(1.0, speed / settings.w);
}
#endif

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
#ifdef SSR_ADAPTIVE
    float support = 0.0, spread = 0.0, confidenceSpread = 0.0, peak = 0.0;
    vec4 neighbors = vec4(0);
#endif
    float strength = mix(.18, .8, smoothstep(.1, .42, center.w));
#ifdef GLTF_SSR
    strength *= settings.x;
#endif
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
#ifdef SSR_ADAPTIVE
        support += w;
        neighbors += w * neighbor;
        float distanceRGB = length(neighbor.rgb - value.rgb);
        spread += w * distanceRGB;
        confidenceSpread += w * abs(delta);
        peak = max(peak, w * distanceRGB);
#endif
        sum += w * neighbor;
        weights += w;
    }
    vec4 classic = sum / weights;
#ifdef SSR_ADAPTIVE
    if (support > 1e-4)
    {
        vec4 mean = neighbors / support;
        vec4 raw = texelFetch(rawSSR, pixel, 0);
        float c = length(value.rgb);
        float m = length(mean.rgb);
        float r = length(raw.rgb);
        float temporalDelta = length(raw.rgb - value.rgb);
        float spatialDelta = length(mean.rgb - value.rgb);
        float norm = 1.0 / (.002 + c + m + r);
        float features[16] = float[16](
            center.w * 2.0, value.a, raw.a, abs(raw.a - value.a),
            support / weights, confidenceSpread / support, c * norm, r * norm,
            spatialDelta * norm, min(2.0, spread / support * norm), min(2.0, peak * norm), c / (.05 + c),
            temporalDelta * norm, length(raw.rgb - mean.rgb) * norm,
            temporalDelta / (.005 + temporalDelta), 1.0);
        vec3 prediction = classic.rgb;
#if defined(SSR_NV) || defined(SSR_SCALAR)
        // The network controls only the RGB blend. Never feed predictions back into history.
        float amount = ssrAmount(features) * min(1.0, (support / weights) / .15);
        prediction = mix(value.rgb, mean.rgb, amount);
#endif
#ifdef SSR_CAPTURE
        collectSSR(pixel, features, raw, classic, value.rgb, prediction);
#endif
        classic.rgb = prediction;
    }
#endif
    return classic;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 world;
    receiver = receiverAt(pixel, world);
#ifdef GLTF_SSR
    if (settings.z > 0.0)
    {
        resolved = vec4(motionColor(pixel), 1.0);
        return;
    }
#endif
    vec4 correction = filterReflection(pixel, receiver);
    vec4 scene = texelFetch(sceneColor, pixel, 0);
#ifdef GLTF_SSR
    // Sky coverage belongs to the forward pass. Only the diagnostic view replaces it.
    resolved = settings.y > 0.0 ? vec4(vec3(correction.a), 1.0)
                                : vec4(max(scene.rgb + correction.rgb, vec3(0)), scene.a);
#else
    resolved = vec4(max(scene.rgb + correction.rgb, vec3(0)), correction.a);
#endif
}
