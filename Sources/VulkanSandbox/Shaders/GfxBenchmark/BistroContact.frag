#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"
#ifndef GLTF_CONTACT_RESOLVE
#include "BistroIBL.glsl"
#include "BistroAmbient.glsl"
#include "BistroLights.glsl"
#include "BistroSun.glsl"
#endif

layout(binding = 9) uniform sampler2D lighting;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 radiance;

// March towards the sun in screen space. A short ray fills gaps left by the
// light-space bias. The shadow map remains responsible for distant and off-screen casters.
float contactVisibility(vec3 world, vec3 g, float depth)
{
    float facing = dot(g, sun.xyz);
    float fade = smoothstep(.025, .18, facing) * (1.0 - smoothstep(18.0, 32.0, depth));
    if (fade <= 0.0)
        return 1.0;

    ivec2 size = textureSize(depthMap, 0);
    float footprint = 2.0 * depth / settings.w;
    vec3 origin = world + g * (.002 + .6 * footprint);
    vec4 start = vp * vec4(origin, 1);
    vec4 end = start + (vp * vec4(sun.xyz, 0)) * settings.x;
    if (min(start.w, end.w) <= material.x)
        return 1.0;

    vec2 a = (start.xy / start.w * .5 + .5) * vec2(size);
    vec2 b = (end.xy / end.w * .5 + .5) * vec2(size);
    vec2 delta = b - a;
    float span = length(delta);
    if (span < 1.5)
        return 1.0;
    float reach = min(span, 48.0);
    int count = min(16, int(ceil(reach)));
    float stride = reach / float(count);
    // Keep a deterministic pattern with FXAA and when inspecting the mask.
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)) + settings.z));
    float bias = .002 + .45 * footprint;
#ifdef GLTF_CONTACT_RESOLVE
    float thickness = material.z + min(material.z, 3.0 * footprint);
#else
    float thickness = .065 + min(.055, 3.0 * footprint);
#endif
    float obstruction = 0.0;
    for (int i = 0; i < count; ++i)
    {
        float distancePx = 1.0 + float(i) + (float(i) + noise) * (stride - 1.0);
        float t = distancePx / span;
        vec2 st = a + t * delta;
        if (any(lessThan(st, vec2(0))) || any(greaterThanEqual(st, vec2(size))))
            break;

        float z = texelFetch(depthMap, ivec2(st), 0).r;
        // Interpolate reciprocal view depth along the projected segment.
        float ray = 1.0 / mix(1.0 / start.w, 1.0 / end.w, t);
#ifdef GLTF_CONTACT_RESOLVE
        // Recover clip W from the actual perspective projection (also with TAA).
        float surface = 1.0 / (inverseVP[2].w * z + inverseVP[3].w);
#else
        float surface = 1.0 / mix(1.0 / material.x, 1.0 / material.y, z);
#endif
        float gap = ray - surface;
        if (gap <= bias || gap >= thickness)
            continue;

        // A sample on the receiver plane is not an occluder, even at grazing angles.
        vec3 caster = worldPosition((floor(st) + .5) / vec2(size), z);
        float height = dot(caster - world, g);
        float hit = smoothstep(.002, .005 + footprint, height) *
                    (1.0 - smoothstep(.55 * thickness, thickness, gap));
        hit *= 1.0 - smoothstep(.55, 1.0, distancePx / reach);
        vec2 border = min(st, vec2(size) - st);
        hit *= smoothstep(0.0, 6.0, min(border.x, border.y));
        obstruction = max(obstruction, hit);
        if (obstruction >= .999)
            break;
    }
    return 1.0 - settings.y * fade * obstruction;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 light = texelFetch(lighting, pixel, 0);
#ifdef GLTF_CONTACT_RESOLVE
    bool show = material.w > 0.0;
    radiance = show ? vec4(1) : vec4(0);
    if (!show && all(lessThanEqual(light.rgb, vec3(0))))
        return;

    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
        return;
    uvec2 high = uvec2(round(texelFetch(surfaceNormals, pixel, 0).zw * 255.0));
    vec4 world = inverseVP * vec4(uv * 2.0 - 1.0, z, 1.0);
    vec3 receiver = geometricNormal(high);
    float contact = contactVisibility(world.xyz / world.w, light.a > .5 ? -receiver : receiver, 1.0 / world.w);
    // Signed additive correction over the opaque HDR target preserves coverage.
    radiance = show ? vec4(vec3(contact), 1.0) : vec4((contact - 1.0) * light.rgb, 0.0);
#else
    // RGB already contains lamp, IBL and emissive terms. A holds the raster visibility.
    radiance = vec4(light.rgb, 1);
    if (light.a <= 0.0)
        return;
    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
        return;

    vec3 base, n, g, emissive;
    vec2 rm, flags;
    loadSurface(pixel, base, rm, n, g, emissive, flags);
    vec3 world = worldPosition(uv, z);
    vec3 v = normalize(eye.xyz - world);
    float depth = 1.0 / mix(1.0 / material.x, 1.0 / material.y, z);
    float contact = contactVisibility(world, g, depth);
    float nv = clamp(dot(n, v), .001, 1.0);
    float rough = clamp(rm.x, .1, 1.0);
    float alpha = rough * rough;
    vec3 f0 = materialF0(base, rm.y, flags.y);
    vec3 diffuse = base * (1.0 - rm.y);
    radiance.rgb += sunlight(world, n, v, nv, alpha * alpha, f0, diffuse, flags.x, light.a * contact);
    radiance.a = contact;
#endif
}
