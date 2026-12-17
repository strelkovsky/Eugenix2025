#version 460

layout(std140, binding = 0) uniform TemporalFrame
{
    mat4 inverseVP;   // Current jittered camera, depth [0,1].
    mat4 previousVP;  // Previous stable camera, clip depth [-w,w].
    vec4 eye;
    vec4 jitter;      // Projection shift in UV units.
};
layout(binding = 5) uniform sampler2D scene;
layout(binding = 6) uniform sampler2D depthMap;
layout(binding = 7) uniform sampler2D previous;
layout(location = 0) out vec4 resolved;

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

vec3 accumulate(ivec2 pixel, vec3 current, vec4 clip, bool sky)
{
    // Centre the reconstruction kernel on the stable grid. Use it even when the
    // previous frame is invalid (camera cut, disocclusion or a screen border).
    ivec2 size = textureSize(scene, 0);
    vec2 shift = jitter.xy * vec2(size);
    vec3 center = encodeColor(current);
    vec3 lo = center, hi = center;
    vec3 sum = vec3(0), squares = vec3(0), filtered = vec3(0);
    float kernel = 0.0;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        ivec2 at = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
        vec3 tap = encodeColor(texelFetch(scene, at, 0).rgb);
        vec2 delta = vec2(x, y) - shift;
        float w = exp2(-3.1 * dot(delta, delta));
        filtered += tap * w;
        kernel += w;
        lo = min(lo, tap);
        hi = max(hi, tap);
        sum += tap;
        squares += tap * tap;
    }
    vec3 value = filtered / kernel;
    if (clip.w <= 0.0 || (!sky && abs(clip.z) > clip.w))
        return decodeColor(value);
    vec2 uv = clip.xy / clip.w * .5 + .5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThanEqual(uv, vec2(1))))
        return decodeColor(value);

    vec2 pos = uv * vec2(size) - .5;
    float motion = length(pos - vec2(pixel));
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    vec3 history = vec3(0);
    float weight = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 at = base + ivec2(x, y);
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            continue;
        vec4 old = texelFetch(previous, at, 0);
        float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);
        bool match = sky ? old.a == 0.0 : old.a > 0.0 && abs(old.a - clip.w) < .008 + .012 * clip.w;
        // A stationary silhouette can alternate between foreground and background
        // solely because of jitter. Keep partial coverage there, reject moving disocclusions.
        if (!match)
            w *= .6 * (1.0 - smoothstep(.1, 1.0, motion));
        history += w * encodeColor(old.rgb);
        weight += w;
    }
    if (weight < .08)
        return decodeColor(value);
    history /= weight;

    vec3 mean = sum / 9.0;
    vec3 sigma = sqrt(max(squares / 9.0 - mean * mean, vec3(0)));
    float speed = smoothstep(.25, 16.0, motion);
    vec3 radius = mix(1.8, 1.15, speed) * sigma + .002;
    vec3 bounded = clipHistory(history, max(lo, mean - radius), min(hi, mean + radius));
    float trust = mix(.92, .57, speed) * smoothstep(.08, .53, weight);
    trust *= 1.0 - .65 * smoothstep(.04, .25, abs(history.x - bounded.x));
    return decodeColor(mix(value, bounded, trust));
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 uv = (vec2(pixel) + .5) / vec2(textureSize(scene, 0));
    vec3 current = texelFetch(scene, pixel, 0).rgb;
    float z = texelFetch(depthMap, pixel, 0).r;
    // The sample moves but the history grid stays fixed. Cancel the current
    // projection offset once, then use a stable matrix to address the last frame.
    vec4 world = inverseVP * vec4((uv + jitter.xy) * 2.0 - 1.0, z, 1);
    float depth = 1.0 / world.w;
    bool sky = z >= 1.0;
    vec3 p = world.xyz * depth;
    vec4 clip = previousVP * (sky ? vec4(p - eye.xyz, 0) : vec4(p, 1));
    resolved = vec4(accumulate(pixel, current, clip, sky), sky ? 0.0 : depth);
}
