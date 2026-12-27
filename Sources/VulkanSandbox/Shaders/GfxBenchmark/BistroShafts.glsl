layout(binding = 9) uniform sampler2D cloudShadow;

float skyVisibility(vec2 st)
{
    return textureLod(cloudShadow, st, 0.0).r;
}

// The extra segment starts beyond the street shadow volume. Integrate the
// moving cloud shadows uniformly in scattered energy, just like the near ray.
float distantVisibility(vec2 start, vec2 nearOffset, vec2 delta, float tau, float jitter)
{
    if (shafts.w == 0.0)
        return 1.0;
    const int taps = 32;
    float opacity = 1.0 - exp(-tau);
    // Estimate a broad penumbra on both sides of the plane containing the
    // view and light rays. Accumulate before boosting contrast to keep the
    // signal continuous and avoid outlining buildings or the solar disc.
    vec2 side = vec2(-delta.y, delta.x);
    side *= min(.24, .047 / max(length(side), 1e-6));
    float sum = 0.0, surround = 0.0;
    for (int i = 0; i < taps; ++i)
    {
        float u = (float(i) + jitter) / float(taps);
        float fraction = tau < .001 ? u : -log(1.0 - u * opacity) / tau;
        vec2 st = start + fraction * delta;
        // Fade in ray space, independent of atlas recentring. Leave room
        // for the centre offset (1/8), the near path and side samples.
        vec2 d = abs(nearOffset + fraction * delta);
        float fade = smoothstep(.22, .28, max(d.x, d.y));
        vec2 shift = side * fraction;
        float adjacent = .5 * (skyVisibility(st + shift) + skyVisibility(st - shift));
        sum += mix(skyVisibility(st), 1.0 - clouds.x, fade);
        surround += mix(adjacent, 1.0 - clouds.x, fade);
    }
    float visibility = sum / float(taps);
    float contrast = (sum - surround) / float(taps);
    return clamp(visibility + 3.5 * shafts.x * contrast, 0.0, 1.0);
}
