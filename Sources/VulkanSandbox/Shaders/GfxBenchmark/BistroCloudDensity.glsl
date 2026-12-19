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
