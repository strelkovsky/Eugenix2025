// Share the warped wave fronts between the surface normal and the
// approximate ray footprint on submerged receivers.
const vec2 waveDirection[4] = vec2[](vec2(12, 5), vec2(-9, 17), vec2(41, -21), vec2(30, 52));
const vec2 waveSlope[4] = vec2[](vec2(.023, .012), vec2(-.014, .022), vec2(.024, -.015), vec2(.015, .025));

vec4 lakePhases(vec2 p, float t, uint seed)
{
    float warp = biomeNoise(p * 2.4 + vec2(.25, -.17) * t, seed);
    float ripple = biomeNoise(p * 8.7 + vec2(-.37, .42) * t, seed + 17u);
    return vec4(dot(p, waveDirection[0]) + t * 1.5 + 6.0 * warp,
                dot(p, waveDirection[1]) - t * 1.9 - 5.0 * warp,
                dot(p, waveDirection[2]) + t * 3.1 + 4.0 * ripple,
                dot(p, waveDirection[3]) - t * 3.7 - 5.0 * ripple);
}

vec2 lakeSlope(vec2 p, float t, uint seed, float detail)
{
    vec4 wave = sin(lakePhases(p, t, seed));
    vec2 slope = waveSlope[0] * wave.x + waveSlope[1] * wave.y;
    slope += detail * (waveSlope[2] * wave.z + waveSlope[3] * wave.w);
    return slope;
}

// Radial wave packets. Differentiate the height envelope as well as
// the carrier, so each crest bends the reflected and transmitted rays.
vec3 impactSlope(vec2 p, float detail)
{
    vec3 sum = vec3(0);
    if (waterResponse.y <= 0.0 || detail <= 0.0)
        return sum;

    for (int i = 0; i < int(waterResponse.x); ++i)
    {
        vec4 hit = impacts[i];
        vec2 delta = p - hit.xy;
        float r = length(delta);
        float age = hit.z;
        float front = .025 + .66 * age;
        float width = .085 + .095 * age;
        float q = (r - front) / width;
        if (abs(q) > 3.0)
            continue;
        float phase = (r - front) * 76.0;
        float spread = exp(-q * q) * exp(-1.35 * age) * (1.0 - smoothstep(1.9, 2.6, age));
        float gain = spread * hit.w * waterResponse.y * detail;
        float slope = sin(phase) + 2.0 * q / (76.0 * width) * cos(phase);
        sum.xy += .27 * gain * slope * delta / max(.018, r);
        sum.z += gain * smoothstep(.32, 1.0, cos(phase)) * (1.0 - smoothstep(.05, .72, age));
    }
    return sum;
}

// A finite camera port cuts the lake at a different height for each
// view ray. Sample the same moving wave fronts as the surface shading.
// Positive values lie on the wet side, in units of the port radius.
float lakePortDistance(vec3 ray, float radius)
{
    vec2 p = eye.xz + radius * ray.xz;
    vec4 phase = lakePhases(p, terrainWater.w, uint(terrainClimate.x));
    float wave = dot(cos(phase), vec4(.024, .018, .008, .005));
    return (terrainWater.x - eye.y) / radius - .82 * ray.y + terrainWater.z * wave;
}

float lakePortCoverage(float line)
{
    return smoothstep(-.012, .012, line);
}

// The same wave curvature focuses light on solid receivers and in the water column.
float lakeFocus(vec4 curvature, float spread)
{
    mat2 gradient = mat2(0.0);
    for (int i = 0; i < 4; ++i)
        gradient += outerProduct(waveSlope[i], waveDirection[i]) * curvature[i];

    float area = determinant(mat2(1.0) - spread * gradient);
    return inversesqrt(area * area + .045);
}
