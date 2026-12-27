#version 460
#include "Bistro.glsl"
#define GLTF_CLOUD_VOLUME
#include "BistroLights.glsl"
#include "BistroFog.glsl"

// settings = range, sampling phase, sea-level extinction / .012, view.
// material = shadow toggle, reserved, height falloff, HG anisotropy.
layout(binding = 5) uniform sampler2D depthMap;
layout(binding = 6) uniform sampler2D shadowMap;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

float shadowTile(vec2 local, float receiver, int tile)
{
    ivec2 size = textureSize(shadowMap, 0);
    ivec2 pixel = ivec2((local * .5 + .5) * float(size.y));
    pixel = clamp(pixel, ivec2(0), ivec2(size.y - 1));
    pixel.x += tile * size.y;
    return step(receiver - .00008, texelFetch(shadowMap, pixel, 0).r);
}

float sunVisibility(vec3 world)
{
    vec3 p = (lightVP * vec4(world, 1)).xyz;
    if (p.z <= 0.0 || p.z >= 1.0)
        return 1.0;

    // The full scene is tile zero. The two cropped cascades have the
    // same light-space Z range. Blend splits as in surface lighting.
    float lit = 0.0, remaining = 1.0;
    if (cascades[0].z > 0.0)
    {
        vec3 weights = cascadeWeights(world);
        for (int i = 0; i < 2; ++i)
        {
            if (weights[i] <= 0.0)
                continue;
            vec2 local = (p.xy - cascades[i].xy) * cascades[i].z;
            if (max(abs(local.x), abs(local.y)) > .93)
                continue;
            lit += weights[i] * shadowTile(local, p.z, i + 1);
            remaining -= weights[i];
        }
    }
    if (remaining > 0.0)
    {
        float edge = smoothstep(.93, 1.0, max(abs(p.x), abs(p.y)));
        float farLit = edge < 1.0 ? shadowTile(p.xy, p.z, 0) : 1.0;
        lit += remaining * mix(farLit, 1.0, edge);
    }
    return clamp(lit, 0.0, 1.0);
}

// Integrate visibility weighted by the energy lost in each ray segment.
// The midpoint density is independent of the substep shadow jitter.
float march(vec3 ray, float path, int steps)
{
    if ((material.x == 0.0 && clouds.x == 0.0) || settings.z == 0.0)
        return 1.0;

    float jitter = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))) + settings.y);
    float stride = path / float(steps);
    vec3 delta = ray * stride;
    float transmission = 1.0, sum = 0.0;
    for (int i = 0; i < steps; ++i)
    {
        float sigma = extinction(eye.y + delta.y * (float(i) + .5));
        float after = transmission * exp(-sigma * stride);
        vec3 point = eye + delta * (float(i) + jitter);
        float lit = material.x != 0.0 ? sunVisibility(point) : 1.0;
        sum += (transmission - after) * lit * cloudTransmission(point * gltfCloudScale);
        transmission = after;
    }
    return transmission < .99999 ? sum / (1.0 - transmission) : 1.0;
}

#ifdef GLTF_VOLUME_RESOLVE
layout(binding = 7) uniform sampler2D volumeMap;

// Use the actual path length, even when a subpixel foreground object
// has no representative in the half-resolution buffer.
float visibility(vec3 ray, float path)
{
    ivec2 size = textureSize(volumeMap, 0);
    vec2 pos = uv * vec2(size) - .5;
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    float sum = 0.0, weights = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 at = clamp(base + ivec2(x, y), ivec2(0), size - 1);
        vec2 tap = texelFetch(volumeMap, at, 0).rg;
        float dz = (tap.y - path) / (.01 + .025 * path);
        vec2 w = mix(1.0 - f, f, vec2(x, y));
        float weight = w.x * w.y * exp2(-dz * dz);
        sum += weight * tap.x;
        weights += weight;
    }
    return weights > .01 ? sum / weights : march(ray, path, 12);
}

float pathExtinction(vec3 ray, float path)
{
    // Split at ground level. Density is constant below Y=0, exponential above.
    float endHeight = eye.y + ray.y * path;
    float low = min(eye.y, endHeight);
    float high = max(eye.y, endHeight);
    if (low >= 0.0)
        return opticalDepth(ray, path);
    if (high <= 0.0)
        return path * extinction(0.0);
    float above = high / (high - low);
    return path * extinction(0.0) * mix(1.0, meanDensity(material.z * high), above);
}
#endif

void main()
{
    ivec2 size = textureSize(depthMap, 0);
    ivec2 at = min(ivec2(uv * vec2(size)), size - 1);
    float z = texelFetch(depthMap, at, 0).r;
    vec2 st = (vec2(at) + .5) / vec2(size);
    vec3 offset = worldPosition(st, min(z, .999999)) - eye;
    float distanceToEye = max(length(offset), 1e-6);
    vec3 ray = offset / distanceToEye;
    float path = z >= 1.0 ? settings.x : min(distanceToEye, settings.x);

#ifdef GLTF_VOLUME_RESOLVE
    float transmission = exp(-pathExtinction(ray, path));
    float lit = visibility(ray, path);
    float phase = phaseHG(dot(ray, sun.xyz), material.w);
    vec3 incident = vec3(.055, .074, .1) + solarIrradiance() * (lit * phase);
    vec3 scatter = .9 * incident * (1.0 - transmission);
    if (settings.w == 1.0)
        result = vec4(scatter, 1);
    else if (settings.w == 2.0)
        result = vec4(vec3(transmission), 1);
    else if (settings.w == 3.0)
        result = vec4(vec3(lit), 1);
    else
        // Premultiplied blending attenuates HDR and the uncovered sky equally.
        result = vec4(scatter, 1.0 - transmission);
#else
    result = vec4(march(ray, path, 32), path, 0, 0);
#endif
}
