#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"

layout(binding = 9) uniform sampler2D lighting;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 bounce;

const int directions = 6;
const int steps = 6;
const float pi = 3.14159265;

// Integrate the visible angular intervals between successive horizon elevations.
// The trace reads the lit scene before SSR, atmosphere, bloom and this frame's bounce.
vec3 gatherLight(ivec2 pixel, vec3 origin, vec3 view, vec3 normal, vec2 dir, float reach, float jitter)
{
    ivec2 size = textureSize(depthMap, 0);
    vec3 axis = (inverseVP * vec4(dir / vec2(size), 0, 0)).xyz;
    vec3 tangent = normalize(axis - view * dot(view, axis));
    vec2 n = vec2(max(.001, dot(normal, view)), dot(normal, tangent));
    float horizon = -normalize(n).y;
    vec3 light = vec3(0);
    for (int i = 0; i < steps; ++i)
    {
        float t = (float(i) + jitter) / float(steps);
        ivec2 at = pixel + ivec2(round(dir * (1.5 + reach * t * t)));
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            break;
        float z = texelFetch(depthMap, at, 0).r;
        if (z >= 1.0)
            continue;
        vec2 st = (vec2(at) + .5) / vec2(size);
        vec3 delta = worldPosition(st, z) - origin;
        float d2 = max(dot(delta, delta), 1e-6);
        if (d2 >= settings.x * settings.x)
            continue;
        vec3 incoming = delta * inversesqrt(d2);
        float elevation = dot(view, incoming);
        float span = elevation - horizon;
        if (span <= 0.0)
            continue;
        float mid = .5 * (elevation + horizon);
        horizon = elevation;
        float cosine = dot(n, vec2(mid, sqrt(max(1.0 - mid * mid, 0.0))));
        uvec2 high = uvec2(round(texelFetch(surfaceNormals, at, 0).zw * 255.0));
        float emitter = dot(geometricNormal(high), -incoming);
        // Reject backfaces and isolated foreground edges at grazing angles.
        float weight = span * max(0.0, cosine) * smoothstep(.02, .38, emitter);
        weight *= 1.0 - smoothstep(.04, 1.0, d2 / (settings.x * settings.x));
        vec2 edge = min(st, 1.0 - st);
        weight *= smoothstep(0.0, .04, min(edge.x, edge.y));
        vec3 radiance = texelFetch(lighting, at, 0).rgb;
        float peak = max(radiance.r, max(radiance.g, radiance.b));
        light += radiance * (weight * min(1.0, settings.w / max(peak, .001)));
    }
    return light;
}

void main()
{
    ivec2 size = textureSize(depthMap, 0);
    ivec2 pixel = min(ivec2(uv * vec2(size)), size - 1);
    float z = texelFetch(depthMap, pixel, 0).r;
    bounce = vec4(0);
    if (z >= 1.0)
        return;

    vec3 world = worldPosition((vec2(pixel) + .5) / vec2(size), z);
    vec3 view = normalize(eye.xyz - world);
    float depth = (vp * vec4(world, 1)).w;
    uvec2 high = uvec2(round(texelFetch(surfaceNormals, pixel, 0).zw * 255.0));
    vec3 normal = geometricNormal(high);
    float reach = min(320.0, settings.x * settings.y / max(depth, .01));
    vec3 origin = world + normal * min(.025, .0015 * depth);
#ifdef GLTF_GI_TRACE
    // Separate the angular and radial sequences. Correlating them makes thin
    // emissive strips leave concentric bands even after temporal accumulation.
    vec3 seed = fract(gl_FragCoord.xyx * vec3(.1031, .1030, .0973));
    seed += dot(seed, seed.yzx + 33.33);
    vec2 shift = fract((seed.xx + seed.yz) * seed.zy);
    float rotation = fract(shift.x + settings.z * .754877666);
    float jitter = fract(shift.y + settings.z * .569840296);
#else
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    float rotation = fract(noise + settings.z * .375);
    float jitter = fract(noise * 7.0 + settings.z * .625);
#endif
    vec3 sum = vec3(0);
    for (int i = 0; i < directions; ++i)
    {
        float phi = 2.0 * pi * (float(i) + rotation) / float(directions);
        sum += gatherLight(pixel, origin, view, normal, vec2(cos(phi), sin(phi)), reach, jitter);
#ifdef GLTF_GI_TRACE
        jitter = fract(jitter + .618033989);
#endif
    }
    // Azimuthal step divided by pi for diffuse reflection. Apply receiver albedo at full resolution.
    bounce = vec4(sum * (2.0 / float(directions)), depth);
}
