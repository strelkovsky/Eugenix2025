// Directional light, orthographic shadow map. Depth differences are linear in metres.
// The disk is fixed in light space, so camera motion and FXAA need no shadow history.
const vec2 disk[16] = vec2[](
    vec2(1.000000, 0.000000),
    vec2(-0.737369, 0.675490),
    vec2(0.087426, -0.996171),
    vec2(0.608439, 0.793601),
    vec2(-0.984713, -0.174182),
    vec2(0.843755, -0.536728),
    vec2(-0.259604, 0.965715),
    vec2(-0.460907, -0.887448),
    vec2(0.939321, 0.343039),
    vec2(-0.924346, 0.381556),
    vec2(0.423846, -0.905734),
    vec2(0.299284, 0.954164),
    vec2(-0.865211, -0.501408),
    vec2(0.976676, -0.214719),
    vec2(-0.575129, 0.818062),
    vec2(-0.128511, -0.991708));

float pcss(vec2 st, float receiver, vec3 n, vec2 texel, float density)
{
    // Depth slope per texel on the receiver plane. Use the actual fetched texel
    // centres to avoid treating a sloped road as a row of nearby blockers.
    float facing = dot(n, sun.xyz);
    float denom = facing < 0.0 ? min(facing, -.1) : max(facing, .1);
    // Convert world distances using this cascade's texel size. The upper
    // penumbra limit stays constant in metres across split boundaries.
    vec2 slope = (lightVP * vec4(n, 0)).xy * shadowFilter.z / (denom * density);
    vec2 filterScale = shadowFilter.xy * density;
    vec2 center = st / texel - .5;
#ifdef GLTF_MATERIAL
    // Equal square tiles in a horizontal atlas. The full-scene tile can be sampled
    // right up to its edge. Keep both texelFetch and the entire 2x2 gather inside it.
    int size = textureSize(shadowMap, 0).y;
    ivec2 first = ivec2(int(st.x / shadowFilter.w) * size, 0);
    ivec2 last = first + size - 1;
    filterScale.y = max(1.0, filterScale.y);
#endif
    float search = min(filterScale.y, receiver * filterScale.x);
    float separation = 0.0;
    float count = 0.0;

    // Include the centre, then sample densely near the contact point.
    for (int i = 0; i <= 16; ++i)
    {
        float t = float(i) / 16.0;
        vec2 delta = disk[i % 16] * (search * t * t);
        ivec2 at = ivec2(floor(center + delta + .5));
#ifdef GLTF_MATERIAL
        at = clamp(at, first, last);
#endif
        float z = texelFetch(shadowMap, at, 0).r;
        vec2 offset = vec2(at) - center;
        float gap = receiver + dot(slope, offset) - z;
        // A blocker outside the cone subtended by the sun cannot cast onto this point.
        float radius = gap * filterScale.x;
        if (gap > 0.0 && dot(offset, offset) <= (radius + 1.0) * (radius + 1.0))
        {
            separation += gap;
            count += 1.0;
        }
    }
    if (count == 0.0)
        return 1.0;

    // radius = tan(angular radius) * average separation / metres per texel.
    float radius = clamp(filterScale.x * separation / count, 1.0, filterScale.y);
    float lit = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        vec2 pos = center + disk[i] * (radius * sqrt((float(i) + .5) / 16.0));
#ifdef GLTF_MATERIAL
        pos = clamp(pos, vec2(first), vec2(last) - .01);
#endif
        vec2 f = fract(pos);
        vec4 depths = textureGather(shadowMap, (pos + .5) * texel, 0);
        // textureGather order is (0,1), (1,1), (1,0), (0,0). Compare before interpolating.
        float z = receiver + dot(slope, floor(pos) - center);
        vec4 visible = step(z + vec4(slope.y, slope.x + slope.y, slope.x, 0), depths);
        lit += mix(mix(visible.w, visible.z, f.x), mix(visible.x, visible.y, f.x), f.y);
    }
    return lit / 16.0;
}
