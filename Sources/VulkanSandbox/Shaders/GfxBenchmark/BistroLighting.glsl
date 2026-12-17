layout(binding = 9) uniform sampler2D shadowMap;
#ifndef CAPTURE_STREET
layout(binding = 10) uniform sampler2D brdfLut;
layout(binding = 11) uniform samplerCube street;
layout(binding = 13) uniform samplerCube iblMaps[4]; // Diffuse E/pi, global specular, two local specular maps.
#endif

float visibility(vec3 world, vec3 n)
{
    vec3 p = (lightVP * vec4(world + n * .025, 1)).xyz;
    vec2 st = p.xy * .5 + .5;
    float inside = 1.0 - smoothstep(.93, 1.0, max(abs(p.x), abs(p.y)));
    float bias = .00008 + .00019 * (1.0 - max(0.0, dot(n, sun.xyz)));
    vec2 texel = 1.0 / textureSize(shadowMap, 0);
    float lit = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            lit += step(p.z - bias, textureLod(shadowMap, st + vec2(i, j) * texel, 0.0).r);
    return mix(.55, lit / 9.0, inside);
}

// Light centres at the front door and below the two awnings, in exported world units.
const vec3 lamps[] = vec3[](
    vec3(-2.95, 4.1, -3.58), vec3(-.85, 4.1, 1.25), vec3(-1.76, 4.5, -7.58),
    vec3(-.01, 4.5, -11.65), vec3(2.75, 4.5, 3.45), vec3(7.2, 4.5, 5.21));

vec3 lanterns(vec3 world, vec3 n)
{
    float irradiance = 0.0;
    for (int i = 0; i < lamps.length(); ++i)
    {
        vec3 delta = lamps[i] - world;
        float d2 = dot(delta, delta);
        float falloff = max(0.0, 1.0 - d2 / 16.0);
        irradiance += max(0.0, dot(n, normalize(delta))) * falloff * falloff / (.4 + d2);
    }
    return vec3(4.0, 1.57, .41) * irradiance;
}

vec4 shadeLegacy(vec3 world, vec3 v, float lit, vec3 n, vec3 base, vec2 rm, vec3 emissive, vec2 flags)
{
    vec3 l = sun.xyz;
    vec3 h = normalize(l + v);
    float nl = max(0.0, dot(n, l));
    float nv = max(.001, dot(n, v));
    float nh = max(.0, dot(n, h));
    float vh = max(.0, dot(v, h));
    float rough = clamp(rm.x, .22, .97);
    vec3 f0 = mix(vec3(.04), base, rm.y);
    vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    float a2 = rough * rough * rough * rough;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float k = (rough + 1.0) * (rough + 1.0) * .125;
    vec3 spec = a2 * f / (4.0 * d * d * mix(nv, 1.0, k) * mix(nl, 1.0, k));
    vec3 diffuse = base * (1.0 - rm.y);
    vec3 light = vec3(2.55, 1.81, 1.02) * lit;
    float back = max(0.0, -dot(n, l)) * flags.x;
    vec3 direct = light * (((1.0 - f) * diffuse + spec) * nl + back * base * 1.2);
    vec3 ambient = mix(vec3(.32, .195, .118), vec3(.35, .50, .72), n.y * .5 + .5);
    vec3 reflection = sky(reflect(-v, n)) * (f0 + (1.0 - f0) * pow(1.0 - nv, 5.0));
    vec3 indirect = diffuse * (ambient + lanterns(world, n)) + reflection * mix(.65, .025, rough);
#ifndef CAPTURE_STREET
    // A single, static street probe is most useful on the windows and polished metal.
    vec3 r = reflect(-v, n);
    vec4 environment = textureLod(street, r, 0.0);
    vec3 reflected = mix(sky(r), environment.rgb, environment.a);
    float glass = flags.y * (.31 + .45 * pow(1.0 - nv, 3.0));
    indirect += reflected * (vec3(glass) + f0 * (1.0 - rough) * rm.y * .65);
#endif
    return vec4(direct + indirect + 6.0 * emissive * vec3(1, .71, .40), 1.0);
}

#include "BistroIBL.glsl"

vec3 directBRDF(vec3 n, vec3 v, vec3 l, float nv, float alpha2, vec3 f0, vec3 diffuse)
{
    float nl = dot(n, l);
    if (nl <= 0.0)
        return vec3(0);

    vec3 h = v + l;
    h *= inversesqrt(max(dot(h, h), 1e-8));
    float nh = clamp(dot(n, h), 0.0, 1.0);
    float vh = clamp(dot(v, h), 0.0, 1.0);
    float distribution = distributionGGX(nh, alpha2);
    float smith = visibilitySmith(nv, nl, alpha2);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    return nl * ((1.0 - fresnel) * diffuse / pi + fresnel * distribution * smith);
}

// Lazarov's analytic approximation of the split-sum BRDF integral.
vec3 environmentBRDF(vec3 f0, float rough, float nv)
{
    vec4 r = rough * vec4(-1, -.0275, -.572, .022) + vec4(1, .0425, 1.04, -.04);
    float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    vec2 scaleBias = vec2(-1.04, 1.04) * a + r.zw;
    return clamp(f0 * scaleBias.x + scaleBias.y, 0.0, 1.0);
}

vec3 streetRadiance(vec3 r, float rough)
{
    vec3 environment = ambientSky(r);
#ifndef CAPTURE_STREET
    // Approximate the specular footprint with a box-filtered mip chain. The probe is
    // cleared to transparent black, so its filtered RGB already includes coverage.
    float lod = log2(1.0 + rough * rough * float(textureSize(street, 0).x) * .35);
    vec4 probe = textureLod(street, r, lod);
    environment = probe.rgb + environment * (1.0 - probe.a);
#endif
    return environment;
}

#ifndef CAPTURE_STREET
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

vec4 shadeBistro(vec3 world, vec3 v, float lit, vec3 n, vec3 base, vec2 rm, vec3 emissive, vec2 flags)
{
    if (!usePBR())
        return shadeLegacy(world, v, lit, n, base, rm, emissive, flags);

    float nv = clamp(dot(n, v), .001, 1.0);
    float rough = clamp(rm.x, .1, 1.0);
    float alpha = rough * rough;
    // A window represents both faces of a thin pane. Approximate their combined
    // normal-incidence reflection as 2F / (1 + F) without adding a second lobe.
    float dielectric = mix(.04, .08 / 1.04, flags.y);
    vec3 f0 = mix(vec3(dielectric), base, rm.y);
    vec3 diffuse = base * (1.0 - rm.y);

    vec3 sunBRDF = directBRDF(n, v, sun.xyz, nv, alpha * alpha, f0, diffuse);
    float transmission = max(0.0, -dot(n, sun.xyz)) * flags.x;
    vec3 direct = vec3(8.7, 6.75, 4.65) * lit * (sunBRDF + transmission * diffuse / pi);
    for (int i = 0; i < lamps.length(); ++i)
    {
        vec3 delta = lamps[i] - world;
        float d2 = dot(delta, delta);
        if (d2 >= 16.0)
            continue;
        vec3 l = delta * inversesqrt(max(d2, 1e-6));
        float window = 1.0 - d2 / 16.0;
        vec3 light = vec3(14.0, 5.9, 1.8) * (window * window / (.4 + d2));
        direct += light * directBRDF(n, v, l, nv, alpha * alpha, f0, diffuse);
    }

    vec3 r = reflect(-v, n);
    vec3 ambient, reflection, response;
#ifndef CAPTURE_STREET
    if (positionStep.w > 0.0)
    {
        vec2 lut = textureLod(brdfLut, vec2(nv, rough), 0.0).rg;
        response = clamp(f0 * lut.x + lut.y, 0.0, 1.0);
        float intensity = positionStep.w;
        ambient = intensity * textureLod(iblMaps[0], n, 0.0).rgb;
        float lod = rough * float(textureQueryLevels(iblMaps[1]) - 1);
        reflection = intensity * streetReflection(world, r, lod);
    }
    else
#endif
    {
        // Bootstrap the captured street with the original analytic PBR lighting.
        ambient = mix(vec3(.25, .155, .095), vec3(.32, .51, .81), n.y * .5 + .5);
        response = environmentBRDF(f0, rough, nv);
        reflection = streetRadiance(r, rough);
    }
    vec3 indirect = (1.0 - response) * diffuse * ambient + response * reflection;
    return vec4(direct + indirect + 6.0 * emissive, 1.0);
}
