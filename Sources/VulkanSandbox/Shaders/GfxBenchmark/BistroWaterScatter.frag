#version 460
#define GLTF_MATERIAL
#ifdef UNDERWATER
#define WATER_OPTICS
#endif
#include "Bistro.glsl"
#include "BistroLights.glsl"

layout(binding = 5) uniform sampler2D opaqueHDR;
layout(binding = 6) uniform sampler2D opaqueDepth;
layout(binding = 7) uniform sampler2D shadowAtlas;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

#ifdef UNDERWATER
#include "BistroLakeWaves.glsl"
#include "BistroUnderwater.glsl"
#endif

#include "BistroWaterMedium.glsl"

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    result = texelFetch(opaqueHDR, pixel, 0);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    float startDepth = terrainWater.x - eye.y;
    if (startDepth <= 0.0 && z >= 1.0)
        return;

    // Clip the camera segment to the submerged half-space. A submerged
    // eye can also see the sky, which is composited later using coverage.
    vec4 point = inverseVP * vec4(uv * 2.0 - 1.0, z, 1.0);
    vec3 delta = point.xyz / max(point.w, 1e-7) - eye;
    float endDepth = startDepth - delta.y;
#ifdef UNDERWATER
    // Intersect in world space even if the surface is nearer than the
    // near plane. Opaque geometry between eye and water always wins.
    vec3 viewDir = normalize(delta);
    float toPlane = startDepth / max(viewDir.y, 1e-5);
    vec3 surface = eye + viewDir * min(toPlane, 40.0);
    float footprint = max(length(dFdx(surface.xz)), length(dFdy(surface.xz)));
    if (endDepth < 0.0 && toPlane < 40.0)
    {
        float detail = 1.0 - smoothstep(.015, .11, footprint);
        vec2 slope = lakeSlope(surface.xz, terrainWater.w, uint(terrainClimate.x), detail);
        slope *= terrainWater.z * (1.0 - smoothstep(3.0, 18.0, toPlane));
        vec3 normal = -normalize(vec3(slope.x, 1, slope.y));
        result = vec4(underwaterInterface(surface, viewDir, normal), 1);
    }
    else if (waterLight.w > 0.0)
        result = vec4(0, 0, 0, 1);
    if (waterLight.w > 0.0 || waterLight.y <= 0.0)
        return;
#endif
    if (max(startDepth, endDepth) <= 0.0)
        return;
    float distanceToHit = max(length(delta), 1e-6);
    vec3 dir = delta / distanceToHit;
    float enter = startDepth < 0.0 ? startDepth / delta.y : 0.0;
    float leave = endDepth < 0.0 ? startDepth / delta.y : 1.0;
    vec3 start = eye + enter * delta;
    float path = min((leave - enter) * distanceToHit, 8.0 / waterLight.y);

    // Henyey-Greenstein phase about the refracted beam. Clouds vary slowly
    // across a ray, while occluders and light extinction vary at each step.
    vec3 beam = lakeBeam();
    const float g = .32;
    float mu = clamp(dot(-beam, dir), -1.0, 1.0);
    float phase = (1.0 - g * g) / (12.56637 * pow(1.0 + g * g - 2.0 * g * mu, 1.5));
    vec3 light = solarIrradiance() * phase * cloudTransmission((start + .5 * path * dir) * gltfCloudScale);
    vec3 ambient = vec3(.13, .22, .29) * (night() ? .07 : 1.0);
    const int steps = 6;
    float ds = path / float(steps);
    vec3 extinction = waterExtinction();
#ifdef UNDERWATER
    // Approximate unresolved grains as a continuous, drifting medium.
    if (air.matter.x > 0.0)
    {
        float silt = suspension(start + .5 * path * dir, air.matter.y);
        extinction += vec3(.32, .36, .38) * (waterLight.y * air.matter.x * silt);
    }
#endif
    vec3 stepT = exp(-extinction * ds);
    vec3 weight = vec3(.17, .45, .57) * (1.0 - stepT);
    vec3 transmission = vec3(1);
    vec3 scatter = vec3(0);
    for (int i = 0; i < steps; ++i)
    {
        vec3 samplePoint = start + dir * ((float(i) + .5) * ds);
        float depth = max(terrainWater.x - samplePoint.y, 0.0);
        vec3 incident = light * exp(-waterExtinction() * (depth / -beam.y)) * waterVisibility(samplePoint);
        scatter += transmission * weight * (ambient + incident);
        transmission *= stepT;
    }
    result.rgb = result.rgb * transmission + scatter;
    result.a = 1.0 - (1.0 - result.a) * transmission.g;
}
