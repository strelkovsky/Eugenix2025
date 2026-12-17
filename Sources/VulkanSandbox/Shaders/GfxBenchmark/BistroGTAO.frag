#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

const float pi = 3.14159265;
const int slices = 3;
const int steps = 5;

// Cosine of the nearest horizon on one side of a slice. An empty half-plane
// ends at the tangent to the receiver, including at the screen boundary.
float horizon(ivec2 pixel, vec3 origin, vec3 v, vec2 offset, float jitter, float tangentCos)
{
    ivec2 size = textureSize(depthMap, 0);
    float best = tangentCos;
    for (int i = 0; i < steps; ++i)
    {
        float t = (float(i) + jitter) / float(steps);
        ivec2 at = pixel + ivec2(round(offset * (t * t) + normalize(offset) * .9));
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            break;
        float z = texelFetch(depthMap, at, 0).r;
        if (z >= 1.0)
            continue;
        vec3 delta = worldPosition((vec2(at) + .5) / vec2(size), z) - origin;
        float d2 = max(dot(delta, delta), 1e-8);
        float falloff = 1.0 - smoothstep(.16, 1.0, d2 / (settings.x * settings.x));
        best = max(best, mix(tangentCos, dot(delta, v) * inversesqrt(d2), falloff));
    }
    return acos(clamp(best, -1.0, 1.0));
}

// Closed-form cosine-weighted visibility integral between the two horizons.
float arc(float h, float angle, vec2 normal)
{
    return .25 * (normal.x + 2.0 * h * normal.y - cos(2.0 * h - angle));
}

void main()
{
    ivec2 size = textureSize(depthMap, 0);
    ivec2 pixel = min(ivec2(uv * vec2(size)), size - 1);
    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
    {
        result = vec4(1, 0, 0, 0);
        return;
    }

    vec2 st = (vec2(pixel) + .5) / vec2(size);
    vec3 world = worldPosition(st, z);
    vec3 view = normalize(eye.xyz - world);
    float depth = (vp * vec4(world, 1)).w;
    uvec2 high = uvec2(round(texelFetch(surfaceNormals, pixel, 0).zw * 255.0));
    vec3 n = geometricNormal(high);
    float radius = min(128.0, settings.x * settings.y / depth);
    vec3 origin = world + view * min(.018, .0015 * depth);
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    float rotation = fract(noise + settings.z * .375);
    float jitter = fract(noise * 7.0 + settings.z * .625);
    float visibility = 0.0;
    for (int i = 0; i < slices; ++i)
    {
        float phi = pi * (float(i) + rotation) / float(slices);
        vec2 dir = vec2(cos(phi), sin(phi));
        // Project the geometric normal onto the plane of this screen line and the view ray.
        vec3 axis = (inverseVP * vec4(dir / vec2(size), 0, 0)).xyz;
        vec3 tangent = normalize(axis - view * dot(view, axis));
        vec2 projected = vec2(max(.001, dot(n, view)), dot(n, tangent));
        float len = length(projected);
        projected /= len;
        float angle = atan(projected.y, projected.x);
        float left = -horizon(pixel, origin, view, -dir * radius, jitter, projected.y);
        float right = horizon(pixel, origin, view, dir * radius, 1.0 - jitter, -projected.y);
        visibility += len * (arc(left, angle, projected) + arc(right, angle, projected));
    }
    result = vec4(clamp(visibility / float(slices), 0.0, 1.0), depth, vec2(high >> 2) / 62.0);
}
