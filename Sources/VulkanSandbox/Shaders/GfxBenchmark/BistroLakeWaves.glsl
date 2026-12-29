// Share the warped wave fronts between the surface normal and the
// approximate ray footprint on submerged receivers.
// Also included by Buoyancy.h. CPU probes follow the same warped
// wave fronts and relative amplitudes as the camera waterline.
#ifdef LAKE_CPU
#define LAKE_FN inline
#else
#define LAKE_FN
#endif
const mat4x2 waveDirection = mat4x2(vec2(12, 5), vec2(-9, 17), vec2(41, -21), vec2(30, 52));

LAKE_FN vec4 lakePhases(vec2 p, float t, uint seed)
{
#ifndef LAKE_CPU
    p -= lakeFlow.xy;
#endif
    float warp = biomeNoise(p * 2.4f + vec2(.25f, -.17f) * t, seed);
    float ripple = biomeNoise(p * 8.7f + vec2(-.37f, .42f) * t, seed + 17u);
    return vec4(dot(p, waveDirection[0]) + t * 1.5f + 6.f * warp,
                dot(p, waveDirection[1]) - t * 1.9f - 5.f * warp,
                dot(p, waveDirection[2]) + t * 3.1f + 4.f * ripple,
                dot(p, waveDirection[3]) - t * 3.7f - 5.f * ripple);
}

LAKE_FN float lakeElevation(vec2 p, float t, uint seed)
{
    return dot(cos(lakePhases(p, t, seed)), vec4(.024f, .018f, .008f, .005f));
}
#undef LAKE_FN

#ifndef LAKE_CPU
const vec2 waveSlope[4] = vec2[](vec2(.023, .012), vec2(-.014, .022), vec2(.024, -.015), vec2(.015, .025));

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

// XY is a surface slope, Z is foam coverage. Both water interfaces use
// the same slope. Only the surface material shades the broken foam.
vec3 boatSlope(vec2 p, float detail)
{
    vec3 sum = vec3(0);
    if (detail <= 0.0)
        return sum;

    for (int i = 0; i < int(waterResponse.w); ++i)
    {
        vec4 bounds = boatWakes[i].bounds;
        if (any(lessThan(p, bounds.xy)) || any(greaterThan(p, bounds.zw)))
            continue;

        vec4 hull = boatWakes[i].hull;
        vec4 shape = boatWakes[i].shape;
        vec4 head = boatWakes[i].path[0];
        vec2 side = vec2(-hull.w, hull.z);
        float beam = shape.y;
        float width = .009 + .17 * beam;
        float bow = wakeSettings.y * smoothstep(.025, .24, shape.z) * (1.0 - smoothstep(.0, .24, head.z));
        if (bow > 0.0)
        {
            // Rounded leading ridge, flaring back along both hull sides.
            vec2 local = vec2(dot(p - hull.xy, hull.zw), dot(p - hull.xy, side));
            float back = 2.0 * shape.x - local.x;
            float radius = .64 * beam;
            vec2 q = vec2(max(0.0, radius - back), local.y);
            float flare = min(.60, .57 * beam / shape.x);
            float d = (length(q) - radius - flare * max(0.0, back - radius)) / width;
            float strength = bow * smoothstep(-beam, .55 * shape.x, local.x);
            vec2 n = (q.x * hull.zw + q.y * side) / max(length(q), .001);
            n += flare * hull.zw * smoothstep(0.0, radius, back);
            float crest = exp(-d * d);
            sum.xy += n * (.53 * d * crest + .14 * sin(3.2 * d) * exp(-.23 * d * d)) * strength;
            sum.z += 1.65 * strength * crest;
        }

        if (wakeSettings.x <= 0.0 || shape.w < 2.0)
            continue;

        // Project onto the closest section of the recorded stern path.
        // Interpolate emission time so a turn never rotates older ripples.
        float best = 1e10;
        vec4 samplePoint = head;
        vec2 course = hull.zw;
        vec4 a = head;
        for (int j = 1; j < int(shape.w); ++j)
        {
            vec4 b = boatWakes[i].path[j];
            vec2 segment = b.xy - a.xy;
            float t = clamp(dot(p - a.xy, segment) / max(dot(segment, segment), 1e-9), 0.0, 1.0);
            vec4 point = mix(a, b, t);
            float d2 = dot(p - point.xy, p - point.xy);
            if (d2 < best)
            {
                samplePoint = point;
                if (dot(segment, segment) > 1e-8)
                    course = -normalize(segment);
                best = d2;
            }
            a = b;
        }
        float age = samplePoint.z;
        float r = sqrt(best);
        float strength = wakeSettings.x * smoothstep(.025, .24, samplePoint.w) *
                         (1.0 - smoothstep(.28, 1.5, age));
        // Suppress the rounded cap of the last segment inside the hull.
        strength *= 1.0 - smoothstep(.0, beam, dot(p - head.xy, hull.zw));
        float distanceRun = age * samplePoint.w;
        float span = .93 * beam + .39 * distanceRun;
        float d = (r - span) / (width + .042 * distanceRun);
        float crest = exp(-.52 * d * d);
        float prop = exp(-5.0 * r * r / (span * span));
        vec2 n = (p - samplePoint.xy) / max(r, .002);
        sum.xy += strength * (.26 * n * sin(2.5 * d) * crest +
                              .085 * course * prop * sin(92.0 * distanceRun + 4.0 * r / span));
        sum.z += strength * (.92 * crest + 1.55 * prop * exp(-.9 * age));
    }
    return sum * detail;
}

// Separate shaft-driven turbulence from the speed-driven V wake. The
// packet centres move with the stream and retain the original jet axes.
vec3 propellerSlope(vec2 p, float detail)
{
    if (washSettings.x == 0.0 || washSettings.y <= 0.0 || detail <= 0.0 ||
        any(lessThan(p, washBounds.xy)) || any(greaterThan(p, washBounds.zw)))
        return vec3(0);

    vec3 sum = vec3(0);
    for (int i = 0; i < int(washSettings.x); ++i)
    {
        vec4 source = wash[i].source;
        vec4 jet = wash[i].jet;
        float age = source.z;
        float width = jet.z + .16 * age;
        vec2 d = p - source.xy;
        if (dot(d, d) > 6.25 * width * width)
            continue;

        vec2 side = vec2(jet.y, -jet.x);
        vec2 q = vec2(dot(d, jet.xy), dot(d, side)) / width;
        float phase = 4.5 * q.x - 26.0 * age;
        q.y += .13 * sin(phase + 2.0 * q.y) - .18 * jet.w;
        float weight = source.w * (1.0 - smoothstep(.08, .60, age));
        float core = exp(-.52 * q.x * q.x - 1.65 * q.y * q.y);
        float swirl = sin(5.0 * q.y + phase) * cos(phase - 3.0 * q.y);
        sum.xy += weight * core * (.21 * jet.xy * sin(phase) + .32 * side * swirl);
        sum.z += weight * core * (.95 + .48 * swirl);
    }
    return sum * detail * washSettings.y;
}

// A finite camera port cuts the lake at a different height for each
// view ray. Sample the same moving wave fronts as the surface shading.
// Positive values lie on the wet side, in units of the port radius.
float lakePortDistance(vec3 ray, float radius)
{
    vec2 p = eye.xz + radius * ray.xz;
    float wave = lakeElevation(p, terrainWater.w, uint(terrainClimate.x));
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
#endif
