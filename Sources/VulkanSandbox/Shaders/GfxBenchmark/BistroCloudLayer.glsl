// Hardware XY filtering and two packed Z slices yield a trilinear noise sample.
layout(binding = 6) uniform sampler2D cloudNoise;

float cloudNoise3D(vec3 point)
{
    vec3 cell = floor(point);
    vec3 f = smoothstep(vec3(0), vec3(1), fract(point));
    vec2 uvw = cell.xy + vec2(37, 17) * cell.z + f.xy + .5;
    vec2 pair = textureLod(cloudNoise, uvw / 256.0, 0.0).rg;
    return mix(pair.x, pair.y, f.z);
}

float cloudDensity(vec3 p, bool fine)
{
    float h = (p.y - cloudBase) / cloudDepth;
    if (h <= 0.0 || h >= 1.0)
        return 0.0;
    float profile = smoothstep(.0, .18, h) * (1.0 - smoothstep(.34, 1.0, h));
    float cover = cloudCover(p.xz);
    // Distort the large lobes and erode their edges at successively smaller scales.
    vec3 q = p / 153.0;
    q += .38 * (cloudNoise3D(q.yzx * 2.7) - .5);
    float shape = .48 * cloudNoise3D(q) + .26 * cloudNoise3D(q.zxy * 2.13);
    if (fine)
    {
        shape += .15 * cloudNoise3D(q.yzx * 4.65) + .075 * cloudNoise3D(q * 10.1);
        shape += .035 * cloudNoise3D(q.zxy * 22.3);
    }
    else
        shape += .13;
    return smoothstep(.475, .655, cover + .96 * (shape - .5) - .35 * (1.0 - profile)) * profile;
}

vec3 cloudLayer(vec3 skyLight, vec3 ray, vec3 disc)
{
    if (ray.y <= .025)
        return skyLight + disc;

    // Integrate along the camera ray, then toward the sun at occupied samples.
    // Offset neighbouring rays to break up horizontal bands at grazing angles.
    // Keep the pattern fixed between frames and in reflection captures.
    float phaseOffset = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    const int steps = 32;
    vec3 origin = eye.xyz;
    origin.xz -= clouds.yz;
    float start = max(0.0, (cloudBase - origin.y) / ray.y);
    float end = (cloudBase + cloudDepth - origin.y) / ray.y;
    if (end <= start)
        return skyLight + disc;
    float ds = (end - start) / float(steps);
    float mu = clamp(dot(ray, sun.xyz), -1.0, 1.0);
    float phase = .075 + .24 * pow(max(mu, 0.0), 12.0);
    vec3 beam = solarIrradiance() * phase;
    float dusk = 1.0 - smoothstep(.08, .42, sun.y);
    vec3 shade = night() ? vec3(.012, .018, .035) :
                 mix(vec3(.30, .39, .54), vec3(.132, .081, .101), dusk);
    vec3 radiance = vec3(0);
    float transmission = 1.0;
    for (int i = 0; i < steps; ++i)
    {
        vec3 p = origin + ray * (start + (float(i) + mix(.5, phaseOffset, 1.0 - smoothstep(.1, .52, ray.y))) * ds);
        float density = cloudDensity(p, true);
        if (density <= 0.0)
            continue;
        float lightDepth = 42.0 * cloudDensity(p + sun.xyz * 21.0, false)
                         + 80.0 * cloudDensity(p + sun.xyz * 82.0, false)
                         + 138.0 * cloudDensity(p + sun.xyz * 191.0, false);
        float visibility = exp(-clouds.w * (lightDepth + 12.0 * density));
        float height = (p.y - cloudBase) / cloudDepth;
        vec3 source = shade * (.68 + height) + beam * (.07 + visibility);
        float opacity = 1.0 - exp(-clouds.w * density * ds);
        radiance += transmission * source * opacity;
        transmission *= 1.0 - opacity;
        if (transmission < .008)
            break;
    }
    // Aerial perspective softens the transition at the distant horizon.
    float fade = smoothstep(.025, .24, ray.y);
    // The HDR disc is orders of magnitude brighter than diffuse sky. Suppress
    // the residual from terminating the march inside an opaque cloud.
    float discT = transmission * smoothstep(.008, .06, transmission);
    return mix(skyLight, radiance + transmission * skyLight, fade) + discT * disc;
}
