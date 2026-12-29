#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"
#include "BistroLights.glsl"
#include "BistroLakeWaves.glsl"

layout(binding = 5) uniform sampler2D opaqueDepth;
layout(binding = 6) uniform sampler2D shadowAtlas;
#include "BistroWaterMedium.glsl"

layout(push_constant) uniform ShaftSettings
{
    mat4 unused;
    vec4 matter;
} pc;

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

// Follow a camera ray through the water and project each point back to
// the interface along the refracted sunlight. Only integrate the focused
// excess here. The ordinary single-scattering pass supplies the baseline.
vec3 underwaterShafts(vec3 dir, float path, vec3 extinction)
{
    float strength = pc.matter.z;
    vec3 beam = refract(-sun.xyz, vec3(0, 1, 0), 1.0 / waterLight.z);
    float slope = 1.0 / max(-beam.y, .01);
    float contrast = smoothstep(0.0, .24, sun.y) * smoothstep(1.0, 1.2, waterLight.z);
    float forward = max(dot(-beam, dir), 0.0);
    vec3 light = solarIrradiance() * (strength * contrast * (.045 + .23 * pow(forward, 4.0)));
    light *= cloudTransmission((eye + .5 * path * dir) * gltfCloudScale);

    // Keep the sample spacing bounded near the camera. Fine caustics
    // lose contrast at distance, even in relatively clear water.
    const int steps = 24;
    float ds = path / float(steps);
    vec3 weight = vec3(.17, .45, .57) * (1.0 - exp(-extinction * ds));
    vec3 radiance = vec3(0);
    for (int i = 0; i < steps; ++i)
    {
        float distanceToEye = (float(i) + .5) * ds;
        vec3 point = eye + dir * distanceToEye;
        float depth = max(terrainWater.x - point.y, 0.0);
        float travel = depth * slope;
        vec3 entry = point - beam * travel;
        float spread = .55 * terrainWater.z * (1.0 - exp(-10.0 * depth));
        vec4 curvature = cos(lakePhases(entry.xz, terrainWater.w, uint(terrainClimate.x)));
        float focus = lakeFocus(curvature, spread);
        // Long waves form coherent shafts. Small ripples break up their edges.
        float crest = smoothstep(-.45, 1.45, curvature.x + curvature.y);
        float gain = max(focus - 1.6, 0.0) * (.2 + 1.8 * crest);
        gain *= smoothstep(.025, .16, distanceToEye) * (1.0 - smoothstep(.5 * shaftRange, shaftRange, distanceToEye));
        gain *= waterVisibility(entry) * waterVisibility(point);
        radiance += gain * exp(-extinction * (distanceToEye + travel));
    }
    return radiance * weight * light;
}

void main()
{
    ivec2 size = textureSize(opaqueDepth, 0);
    ivec2 pixel = min(ivec2(uv * size), size - 1);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    vec4 hit = inverseVP * vec4(uv * 2.0 - 1.0, z, 1);
    vec3 delta = hit.xyz / max(hit.w, 1e-7) - eye;
    float distanceToHit = max(length(delta), 1e-6);
    vec3 dir = delta / distanceToHit;
    float path = min(distanceToHit, shaftRange);
    if (dir.y > 0.0)
        path = min(path, (terrainWater.x - eye.y) / dir.y);

    vec3 extinction = mediumExtinction(eye + .5 * path * dir, pc.matter.xy);
    result = vec4(underwaterShafts(dir, path, extinction), path);
}
