#version 460

layout(std140, binding = 0) uniform TemporalFrame
{
    vec4 jitter; // XY projection shift in render UV, ZW display size in pixels.
};
layout(binding = 5) uniform sampler2D scene;
layout(binding = 6) uniform sampler2D velocity;
layout(binding = 7) uniform sampler2D previous;
layout(location = 0) out vec4 resolved;

#ifdef OUTPUT_MOTION
layout(location = 1) out vec4 displayMotion;
#endif

vec4 readMotion(ivec2 pixel)
{
    vec4 v = texelFetch(velocity, pixel, 0);
#ifdef TSR
    v.xy *= jitter.zw / vec2(textureSize(velocity, 0));
#endif
    return v;
}

const float mixedCoverage = -65504.0; // Outside the signed scene depth range.

// Work in a reversible, luminance-compressed YCoCg space. Very bright
// highlights then carry less weight when neighbouring samples disagree.
vec3 encodeColor(vec3 rgb)
{
    float y = dot(rgb, vec3(.25, .5, .25));
    return vec3(y, .5 * (rgb.r - rgb.b), rgb.g - y) / (1.0 + y);
}

vec3 decodeColor(vec3 c)
{
    vec3 rgb = vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
    return clamp(rgb / max(1.0 - c.x, 1e-5), 0.0, 65504.0);
}

// Intersect the line from the neighbourhood centre to history with the
// colour box. Clipping along the line preserves hue better than per-channel saturation.
vec3 clipHistory(vec3 history, vec3 lo, vec3 hi)
{
    vec3 center = .5 * (lo + hi);
    vec3 delta = history - center;
    vec3 unit = abs(delta) / max(.5 * (hi - lo), vec3(.0001));
    return center + delta / max(1.0, max(unit.x, max(unit.y, unit.z)));
}

vec3 accumulate(ivec2 pixel, vec2 shift, vec3 current, vec4 motion, out float historyDepth)
{
    // Centre the reconstruction kernel on the stable grid. Use it even when the
    // previous frame is invalid (camera cut, disocclusion or a screen border).
    ivec2 size = textureSize(scene, 0);
    vec3 center = encodeColor(current);
    vec3 lo = center, hi = center;
    vec3 sum = vec3(0), squares = vec3(0), filtered = vec3(0);
    float kernel = 0.0;
#ifdef TSR
    // At fast silhouettes the depth test can reject the entire history.
    // Widen the current footprint there to antialias wires and railings.
    float soften = motion.w < 0.0 ? 1.0 : smoothstep(.5, 4.0, length(motion.xy));
#endif
    historyDepth = motion.z;
    vec4 nearest = motion;
    float divergence = 0.0;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        ivec2 at = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
        vec3 tap = encodeColor(texelFetch(scene, at, 0).rgb);
        vec2 delta = vec2(x, y) - shift;
#ifdef TSR
        // Compact radial kernel. Its small negative lobe retains fine structure
        // between samples. Bound the result before undoing HDR compression.
        float r2 = dot(delta, delta);
        float a = max(1.0 - .25 * r2, 0.0);
        float sharp = (1.0 - r2) * a * a * a * a * a;
        float w = mix(sharp, exp2(-3.1 * r2), .75 * soften);
#else
        float w = exp2(-3.1 * dot(delta, delta));
#endif
        filtered += tap * w;
        kernel += w;
        lo = min(lo, tap);
        hi = max(hi, tap);
        sum += tap;
        squares += tap * tap;

        // Dilate velocities at moving silhouettes. Only the cross is needed,
        // so a diagonal foreground sample cannot pull a full pixel of history.
        if (abs(x) + abs(y) == 1)
        {
            vec4 v = readMotion(at);
            // The reconstruction kernel can mix a moving sample into a static
            // neighbour. Mark that footprint as well, including on the first frame.
            if (v.z < 0.0 && motion.z >= 0.0)
                historyDepth = mixedCoverage;
            if (v.w < 0.0)
                continue;
            vec2 diff = v.xy - motion.xy;
            divergence = max(divergence, dot(diff, diff));
            if (v.z != 0.0 && (nearest.z == 0.0 || abs(v.z) < abs(nearest.z)))
                nearest = v;
        }
    }
    vec3 value = filtered / kernel;
#ifdef TSR
    value = clipHistory(value, lo, hi);
#endif
    if (motion.w < 0.0)
        return decodeColor(value);

    // A large velocity jump often means a disocclusion. Keep the centre
    // surface classification even when borrowing a foreground vector.
    bool dynamicSurface = motion.z < 0.0;
    float edge = smoothstep(.25, 2.0, sqrt(divergence));
    if (length(nearest.xy - motion.xy) > .5)
        motion = nearest;
    // History always lives on the stable display grid, even on a camera cut
    // when the fallback binding is the smaller current frame.
    vec2 pos = gl_FragCoord.xy - .5 + motion.xy;
    float speedPx = length(motion.xy);
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    vec3 history = vec3(0);
    float weight = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 at = base + ivec2(x, y);
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, ivec2(jitter.zw))))
            continue;
        vec4 old = texelFetch(previous, at, 0);
        // Never apply the stationary jitter exception to a newly uncovered
        // background pixel. Its velocity can be zero while the occluder moves.
        if ((old.a < 0.0) != dynamicSurface || old.a == mixedCoverage)
            continue;
        float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);
        bool match = motion.w == 0.0 ? old.a == 0.0 :
                     old.a != 0.0 && abs(abs(old.a) - motion.w) < .008 + .012 * motion.w;
        // A stationary silhouette can alternate between foreground and background
        // solely because of jitter. Keep partial coverage there, reject moving disocclusions.
        if (!match)
            w *= .6 * (1.0 - smoothstep(.1, 1.0, speedPx)) * (1.0 - edge);
        history += w * encodeColor(old.rgb);
        weight += w;
    }
    if (weight < .08)
        return decodeColor(value);
    history /= weight;

    vec3 mean = sum / 9.0;
    vec3 sigma = sqrt(max(squares / 9.0 - mean * mean, vec3(0)));
    float speed = smoothstep(.25, 16.0, speedPx);
    float still = (1.0 - smoothstep(.02, .45, speedPx)) * (1.0 - edge);
    // Subpixel highlights can vanish for one Halton phase. Give a stable
    // neighbourhood a little headroom without relaxing moving silhouettes.
    vec3 radius = mix(1.85, 1.1, max(speed, edge)) * sigma + .002;
    vec3 margin = still * (.006 + .2 * sigma);
    lo -= margin;
    hi += margin;
    radius += margin;
    vec3 bounded = clipHistory(history, max(lo, mean - radius), min(hi, mean + radius));
    float trust = mix(.935, .59, speed) + .032 * still;
#ifdef TSR
    // A jitter phase that landed close to this output pixel contributes more
    // detail than one reconstructed between four distant samples.
    float proximity = exp2(-8.0 * dot(shift, shift));
    trust = mix(min(trust + .04, .98), trust - .10, proximity);
#endif
    trust *= smoothstep(.08, .53, weight) * (1.0 - .65 * edge);
    trust *= 1.0 - .65 * smoothstep(.04, .25, abs(history.x - bounded.x));
    return decodeColor(mix(value, bounded, trust));
}

void main()
{
    vec2 size = vec2(textureSize(scene, 0));
    vec2 shift = jitter.xy * size;
#ifdef TSR
    // Map display sample centres into the jittered input grid. Keep the
    // fractional phase per pixel, including for non-integral resolution ratios.
    vec2 source = gl_FragCoord.xy * (size / jitter.zw) + shift - .5;
    ivec2 pixel = clamp(ivec2(floor(source + .5)), ivec2(0), ivec2(size) - 1);
    shift = clamp(source - vec2(pixel), vec2(-.5), vec2(.5));
#else
    ivec2 pixel = ivec2(gl_FragCoord.xy);
#endif
    vec4 motion = readMotion(pixel);
#ifdef OUTPUT_MOTION
    displayMotion = motion;
#endif
    vec3 current = texelFetch(scene, pixel, 0).rgb;
    float depth;
    vec3 rgb = accumulate(pixel, shift, current, motion, depth);
    resolved = vec4(rgb, depth);
}
