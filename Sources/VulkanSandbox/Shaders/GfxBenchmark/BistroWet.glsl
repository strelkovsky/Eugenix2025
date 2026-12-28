// A world-locked height field keeps puddles continuous across UV seams.
vec2 wetHash(vec2 p)
{
    vec3 h = fract(p.xyx * vec3(.1031, .1030, .0973));
    h += dot(h, h.yzx + 33.33);
    return fract((h.xx + h.yz) * h.zy);
}

float wetNoise(vec2 p)
{
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(wetHash(cell).x, wetHash(cell + vec2(1, 0)).x, f.x),
               mix(wetHash(cell + vec2(0, 1)).x, wetHash(cell + 1.0).x, f.x), f.y);
}

// Expand from one impact per cell. Keep the wave inside the cell and
// fade it before the next impact so there are no discontinuities at wrap.
vec2 rippleSlope(vec2 p, float time)
{
    vec2 random = wetHash(floor(p));
    float age = fract(time * (1.1 + random.y) + random.x);
    vec2 d = fract(p) - (.34 + .32 * random);
    float r = length(d);
    float wave = r - .33 * age;
    float envelope = (1.0 - smoothstep(.015, .09, abs(wave))) * smoothstep(.0, .1, age) * (1.0 - age);
    return d * (sin(wave * 100.0) * envelope / max(r, .005));
}

// Return the surviving normal-map amplitude for specular variance filtering.
float wetSurface(vec3 point, vec3 g, bool pavement, inout vec3 base, inout vec3 n, inout float roughness)
{
    float wet = weather.x * smoothstep(.04, .85, g.y);
#ifdef GLTF_MATERIAL
    if (wet <= 0.0 || rainExposure(localDepth, point) == 0.0)
        return 1.0;
    // The viewer fits objects to a unit radius. Keep its explicit sky and cloud
    // controls independent of rain, using settings.z for ripple intensity.
    const float scale = 3.5;
    float rainfall = settings.z;
#else
    if (wet <= 0.0 || rainExposure(lampAtlas, point) == 0.0)
        return 1.0;
    const float scale = 1.0;
    float rainfall = weather.y;
#endif

    float pool = 0.0;
    vec2 slope = vec2(0);
    if (pavement && g.y > .9)
    {
        vec2 p = point.xz * scale;
        float basin = .62 * wetNoise(p * .61) + .28 * wetNoise(p * 2.3) + .10 * wetNoise(p * 9.0);
        pool = smoothstep(.43, .995, wet) * smoothstep(.46, .57, basin) * smoothstep(.9, .99, g.y);
#ifndef CAPTURE_STREET
        float rain = rainfall * pool * (1.0 - smoothstep(5.0, 15.0, distance(eye.xyz, point) * scale));
        if (rain > 0.0)
        {
            slope = rippleSlope(p * 1.6, weather.z) + rippleSlope(p.yx * 2.1 + .37, weather.z).yx;
            slope *= .085 * rain;
        }
#endif
    }

    // Retain the stone's structure under a wet film. Standing water smooths
    // the shading normal without moving the geometric normal used by shadows.
    base *= 1.0 - .29 * wet - .23 * pool;
    float film = min(roughness, .12 + .22 * roughness);
    roughness = mix(mix(roughness, film, wet), .085, pool);
    float flatten = .18 * wet + .81 * pool;
    n = normalize(mix(n, g, flatten) + vec3(slope.x, 0, slope.y));
    return 1.0 - flatten;
}
