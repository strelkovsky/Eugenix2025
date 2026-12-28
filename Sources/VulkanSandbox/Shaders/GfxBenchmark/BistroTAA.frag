#version 460

layout(std140, binding = 0) uniform TemporalFrame
{
    vec4 jitter; // XY projection shift in render UV, ZW display size in pixels.
    vec4 temporal; // glTF: valid frame count, history cap, previous jitter in UV.
#ifdef GLTF_TAA
    vec4 rejection; // Strength, temporal stability, raster transition, unused.
#endif
};
layout(binding = 5) uniform sampler2D scene;
layout(binding = 6) uniform sampler2D velocity;
layout(binding = 7) uniform sampler2D previous;
layout(location = 0) out vec4 resolved;

#ifdef GLTF_TAA
// glTF presentation composites the sky after TAA. Preserve premultiplied
// coverage in the HDR target and store signed history depth separately.
layout(binding = 8) uniform sampler2D previousDepth;
layout(location = 1) out vec4 historyMetadata;
float coverage;
float historyTrust = 0.0; // Every early return discards history.
#endif

#ifdef OUTPUT_MOTION
#ifdef GLTF_TAA
layout(location = 2) out vec4 displayMotion;
#else
layout(location = 1) out vec4 displayMotion;
#endif
#endif

vec4 readMotion(ivec2 pixel)
{
    vec4 v = texelFetch(velocity, pixel, 0);
#ifdef GLTF_TAA
    // SSR samples jittered history, TAA and TSR sample the stable display grid.
    if (v.w == 0.0)
        return vec4(0);
    vec2 delta = (v.xy + jitter.xy - temporal.zw) * jitter.zw;
    return vec4(delta, v.w, v.z > 0.0 ? v.z : -1.0);
#elif defined(TSR)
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
#ifdef GLTF_TAA
    float alphaSum = 0.0;
    float alphaLo = 1.0, alphaHi = 0.0;
#endif
#ifdef TSR
    vec4 spatial = vec4(0);
#endif
#ifdef TSR
    // At fast silhouettes the depth test can reject the entire history.
    // Widen the current footprint there to antialias wires and railings.
    float soften = motion.w < 0.0 ? 1.0 : smoothstep(.5, 4.0, length(motion.xy));
#endif
    historyDepth = motion.z;
    bool stable = temporal.y > 0.0;
    bool dynamicSurface = motion.z < 0.0;
    vec4 nearest = motion;
    float movingCoverage = 0.0;
    float depthEdge = 0.0;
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
        float smoothWeight = exp2(-3.1 * r2);
        spatial += vec4(tap, 1.0) * smoothWeight;
        float w = mix(sharp, smoothWeight, .75 * soften);
#else
        float w = exp2(-3.1 * dot(delta, delta));
#endif
#ifdef GLTF_TAA
        float alpha = texelFetch(scene, at, 0).a;
        alphaSum += alpha * w;
        alphaLo = min(alphaLo, alpha);
        alphaHi = max(alphaHi, alpha);
#endif
        filtered += tap * w;
        kernel += w;
        lo = min(lo, tap);
        hi = max(hi, tap);
        sum += tap;
        squares += tap * tap;

        // Use the cross for velocity divergence. The wider colour filter
        // also needs coverage from the diagonal taps near moving silhouettes.
        bool crossTap = abs(x) + abs(y) == 1;
        if (crossTap || (stable && x != 0 && y != 0))
        {
            vec4 v = readMotion(at);
            if ((v.z < 0.0) != dynamicSurface)
            {
                // A moving silhouette can contaminate the opposite layer even
                // through a diagonal tap. Never carry that footprint forward.
                movingCoverage += abs(w);
                if (!dynamicSurface && (crossTap || abs(w) > .01))
                    historyDepth = mixedCoverage;
            }
            if (!crossTap)
                continue;
            float dz = abs(abs(v.z) - abs(motion.z));
            depthEdge = max(depthEdge, smoothstep(.02, .10, dz / max(abs(motion.z), .1)));
            if (v.w < 0.0)
                continue;
            vec2 diff = v.xy - motion.xy;
            divergence = max(divergence, dot(diff, diff));
            if (v.z != 0.0 && (nearest.z == 0.0 || abs(v.z) < abs(nearest.z)))
                nearest = v;
        }
    }
    vec3 value = filtered / kernel;
#ifdef GLTF_TAA
#ifdef TSR
    // A negative reconstruction lobe must not extrapolate silhouette coverage.
    coverage = clamp(alphaSum / kernel, alphaLo, alphaHi);
#else
    coverage = alphaSum / kernel;
#endif
    float historyAlpha = 0.0;
    float matched = 0.0, previousTrust = 0.0;
    vec2 previousVelocity = vec2(0);
#endif
#ifdef TSR
    value = clipHistory(value, lo, hi);
#endif
    // Colour history can reset independently of velocity (for example after
    // editing fog). The fallback binding then has render dimensions, not display dimensions.
    if (temporal.x < 1.0 || motion.w < 0.0)
        return decodeColor(value);

    // At disocclusions the closest neighbour may belong to a different
    // object. Follow the centre surface and test its own expected depth.
    float edge = smoothstep(.25, 2.0, sqrt(divergence));
    if (!stable && length(nearest.xy - motion.xy) > .5)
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
#ifdef GLTF_TAA
        float oldAlpha = old.a;
        vec4 metadata = texelFetch(previousDepth, at, 0);
        old.a = metadata.x;
#endif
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
        {
            float stationary = 1.0 - smoothstep(.1, 1.0, speedPx);
            // Thin static geometry can cross a sample even in camera motion.
            // Keep partial coverage only when both sides move together.
            if (stable && !dynamicSurface && movingCoverage == 0.0)
                stationary = max(stationary, .45 * depthEdge);
            w *= .6 * stationary * (1.0 - edge);
        }
#ifdef GLTF_TAA
        // Partial silhouette coverage is useful for AA, but is weaker
        // evidence than a sample that actually passed the depth test.
        if (match)
        {
            matched += w;
            previousVelocity += w * metadata.zw;
        }
        previousTrust += w * metadata.y;
        historyAlpha += w * oldAlpha;
#endif
        history += w * encodeColor(old.rgb);
        weight += w;
    }
#ifdef TSR
    // A newly exposed background has no temporal antialiasing yet. Use a
    // positive spatial kernel there to avoid ringing until history recovers.
    if (stable && !dynamicSurface)
        value = mix(spatial.rgb / spatial.a, value, smoothstep(.1, .7, weight));
#endif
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
    if (stable && !dynamicSurface)
    {
        // Thin static features can disappear from the jittered input for a phase.
        // Leave a small colour margin only where motion and depth agree.
        margin += still * (.006 + .12 * sigma);
    }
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
    if (stable)
    {
        float mixed = smoothstep(.01, .28, movingCoverage / kernel);
        // Keep matching subpixel samples on static geometry. At a moving
        // silhouette prefer this frame, including on surfaces with equal luma.
        float reactive = max(mixed, dynamicSurface ? edge : 0.0);
        vec3 change = abs(value - history);
        vec3 excess = max(change - sigma, vec3(0));
        float residual = max(excess.x, max(excess.y, excess.z));
        reactive = max(reactive, smoothstep(.025, .16, residual));
        float quiet = still * (1.0 - reactive);
        trust = mix(trust, .98, quiet);
        float reject = mix(.65 - .15 * depthEdge, .85, reactive);
        trust *= smoothstep(.08, .53, weight) * (1.0 - reject * edge);
        trust *= 1.0 - .82 * reactive;
        // Limit the influence of a single unfiltered sample immediately after a cut.
        trust = min(trust, temporal.x / (temporal.x + 1.0));
    }
    else
        trust *= smoothstep(.08, .53, weight) * (1.0 - .65 * edge);
    trust *= 1.0 - .65 * smoothstep(.04, .25, abs(history.x - bounded.x));
#ifdef GLTF_TAA
    trust = min(trust, temporal.y);
    float oldCoverage = clamp(historyAlpha / weight, alphaLo, alphaHi);
    // Drop stale transparent layers. BLEND has no independent velocity.
    trust *= 1.0 - smoothstep(.1, .6, abs(coverage - oldCoverage)) * speed;
    if (rejection.x > 0.0)
    {
        // A newly exposed background may have zero velocity. Use the velocities
        // around it too, without penalising a stationary jittered silhouette.
        float motionRisk = max(edge, smoothstep(.3, 3.0, speedPx));
        float uncovered = (1.0 - smoothstep(.12, .85, matched)) * motionRisk;
        float alphaChange = smoothstep(.03, .32, abs(coverage - historyAlpha / weight));

        // Compare against the unbounded sample: clipping can hide a stale
        // highlight. Normalise by local contrast so fine texture survives.
        vec3 error = abs(history - value) / (.025 + sigma);
        float disagreement = smoothstep(.65, 1.65, max(error.x, max(error.y, error.z)));
        float clipping = smoothstep(.012, .10, length(history - bounded));
        float reactive = max(uncovered, alphaChange * mix(.4, 1.0, motionRisk));
        reactive = max(reactive, max(disagreement, clipping) * mix(.15, 1.0, motionRisk));

        // Recover gradually after a rejection instead of immediately assigning
        // a full history weight to a single sample at a moving edge.
        float confidence = previousTrust / weight;
        float limit = mix(.55 + .45 * confidence, 1.0, 1.0 - motionRisk);
        float safe = min(trust, limit) * (1.0 - reactive);
        if (rejection.y > 0.0 && temporal.x > 1.0)
        {
            // Only compare velocities from the same layer. Both are measured
            // in display pixels, so neither jitter nor a DRS step is motion.
            float support = smoothstep(.15, .85, matched);
            vec2 prior = previousVelocity / max(matched, .0001);
            float acceleration = length(motion.xy - prior) / (1.0 + .12 * speedPx);
            float turn = smoothstep(.35, 2.5, acceleration) * support;
            float risk = max(disagreement, max(clipping, alphaChange));

            // Keep well-supported stationary detail across Halton phases.
            // Never lock a changed highlight, a mixed footprint or an alpha edge.
            float lock = still * support * smoothstep(.55, .88, confidence);
            lock *= (1.0 - max(turn, rejection.z)) * (1.0 - max(alphaChange, clipping));
            vec3 excess = abs(history - value) - sigma;
            lock *= 1.0 - smoothstep(.02, .10, max(excess.x, max(excess.y, excess.z)));
            safe = mix(safe, trust, lock);

            // A reversal or abrupt stop alone is not a disocclusion. Reduce
            // stale contributions where the new footprint also disagrees.
            float contrast = smoothstep(.025, .16, sigma.x);
            float stale = turn * max(risk, .55 * contrast);
            float resampled = rejection.z * max(risk, contrast);
            safe *= 1.0 - max(.8 * stale, .38 * resampled);
        }
        trust = mix(trust, safe, rejection.x);
    }
    historyTrust = trust;
    coverage = mix(coverage, oldCoverage, trust);
#endif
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
#ifdef GLTF_TAA
    // Keep the glTF UV/depth encoding for the existing full-resolution lens passes.
    displayMotion = texelFetch(velocity, pixel, 0);
#else
    displayMotion = motion;
#endif
#endif
    vec3 current = texelFetch(scene, pixel, 0).rgb;
    float depth;
    vec3 rgb = accumulate(pixel, shift, current, motion, depth);
#ifdef GLTF_TAA
    resolved = vec4(rgb, coverage);
    // Invalid previous projections must not seed a spurious acceleration.
    vec2 velocityPx = motion.w < 0.0 ? vec2(0) : clamp(motion.xy, -65504.0, 65504.0);
    historyMetadata = vec4(depth, historyTrust, velocityPx);
#else
    resolved = vec4(rgb, depth);
#endif
}
