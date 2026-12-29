#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"
#include "BistroLights.glsl"

layout(push_constant) uniform Particles
{
    mat4 unused;
    vec4 matter;
    vec4 jitter;
} pc;

layout(binding = 6) uniform sampler2D opaqueDepth;
layout(binding = 7) uniform sampler2D shadowAtlas;
#include "BistroWaterMedium.glsl"

layout(location = 0) in vec2 disk;
layout(location = 1) flat in vec3 center;
layout(location = 2) flat in float strength;
layout(location = 0) out vec4 result;

void main()
{
    float r2 = dot(disk, disk);
    if (r2 >= 1.0)
        discard;

    // Compare in linear view depth, then soften intersections with the bed
    // and clip each billboard at the same interface as the volume pass.
    // Stable display pixels sample the jittered raster, including TSR/DRS.
    vec2 st = gl_FragCoord.xy * pc.matter.zw + pc.jitter.xy;
    vec2 ndc = st * 2.0 - 1.0;
    ivec2 size = textureSize(opaqueDepth, 0);
    ivec2 pixel = clamp(ivec2(st * size), ivec2(0), size - 1);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    float hit = 1.0 / max((inverseVP * vec4(ndc, z, 1)).w, 1e-7);
    float gap = hit - 1.0 / gl_FragCoord.w;
    vec4 point = inverseVP * vec4(ndc, gl_FragCoord.z, 1);
    float depth = terrainWater.x - point.y / point.w;
    if (gap <= 0.0 || depth <= 0.0)
        discard;

    vec3 beam = lakeBeam();
    vec3 path = center - eye;
    float forward = max(dot(-beam, normalize(path)), 0.0);
    vec3 ambient = vec3(.10, .16, .19) * (night() ? .07 : 1.0);
    vec3 light = solarIrradiance() * (.13 + .36 * pow(forward, 8.0));
    light *= cloudTransmission(center * gltfCloudScale) * waterVisibility(center);
    light *= exp(-waterExtinction() * (depth / max(-beam.y, .01)));
    float fade = strength * smoothstep(0.0, .018, gap) * smoothstep(0.0, .004, depth);
    fade *= mix(.45, 1.25, suspension(center, pc.matter.y));
    float profile = exp(-4.5 * r2) * (1.0 - r2);
    result = vec4((ambient + light) * exp(-waterExtinction() * length(path)) * (profile * fade), 0);
}
