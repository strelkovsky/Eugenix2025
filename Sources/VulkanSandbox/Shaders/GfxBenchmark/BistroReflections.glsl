#include "BistroAmbient.glsl"

#if !defined(CAPTURE_STREET) || defined(GLTF_IBL)
vec3 projectedDirection(ReflectionProbe probe, vec3 point, vec3 ray)
{
    // Only called inside the proxy. The nearest forward face is the exit.
    vec3 distanceToFace = mix(probe.upper.xyz - point, point - probe.lower.xyz, lessThan(ray, vec3(0)));
    vec3 speed = abs(ray);
    vec3 t = distanceToFace / max(speed, vec3(1e-6));
    t = mix(vec3(1e20), t, greaterThan(speed, vec3(1e-6)));
    vec3 hit = point + ray * min(min(t.x, t.y), t.z);
    return hit - probe.center.xyz;
}
#endif

#ifndef CAPTURE_STREET
layout(binding = 10) uniform sampler2D brdfLut;
layout(binding = 13) uniform samplerCube iblMaps[4]; // Diffuse E/pi, global specular, two local specular maps.

// The street frame is shared by the two oriented boxes. A point on a facade or on
// the pavement should keep its local reflection even close to the ground plane.
float probeWeight(ReflectionProbe probe, vec3 point)
{
    vec3 inside = min(point - probe.lower.xyz, probe.upper.xyz - point);
    float sides = smoothstep(0.0, probe.center.w, min(inside.x, inside.z));
    float bottom = smoothstep(0.0, .25, point.y - probe.lower.y);
    float top = smoothstep(0.0, probe.upper.y - 5.0, probe.upper.y - point.y);
    return sides * bottom * top;
}

vec3 streetReflection(vec3 world, vec3 r, float lod)
{
    if (probeFrame.z == 0.0)
        return textureLod(iblMaps[1], r, lod).rgb;

    float c = probeFrame.x, s = probeFrame.y;
    mat3 toStreet = mat3(vec3(c, 0, -s), vec3(0, 1, 0), vec3(s, 0, c));
    vec3 point = toStreet * world;
    vec3 ray = toStreet * r;
    vec2 w = vec2(probeWeight(probes[0], point), probeWeight(probes[1], point));
    float globalWeight = (1.0 - w.x) * (1.0 - w.y);
    vec3 radiance = vec3(0);
    if (globalWeight > 0.0)
        radiance = globalWeight * textureLod(iblMaps[1], r, lod).rgb;

    // Share the remaining energy in the overlap. Keep sampler indices constant
    // so the direct path needs no non-uniform descriptor indexing.
    w *= (1.0 - globalWeight) / max(w.x + w.y, 1e-6);
    if (w.x > 0.0)
    {
        vec3 direction = probeFrame.z > 1.0 ? transpose(toStreet) * projectedDirection(probes[0], point, ray) : r;
        radiance += w.x * textureLod(iblMaps[2], direction, lod).rgb;
    }
    if (w.y > 0.0)
    {
        vec3 direction = probeFrame.z > 1.0 ? transpose(toStreet) * projectedDirection(probes[1], point, ray) : r;
        radiance += w.y * textureLod(iblMaps[3], direction, lod).rgb;
    }
    return radiance;
}
#endif
