// The cloud deck and its projected shadow share the same moving weather field.
// Distances are in metres, with Y up in Bistro's world space.
const float cloudBase = 680.0;
const float cloudDepth = 310.0;
// The normalized glTF viewer uses a miniature landscape for the weather field.
const float gltfCloudScale = 64.0;

float cloudHash(vec2 cell)
{
    vec3 h = fract(cell.xyx * vec3(.1031, .1030, .0973));
    h += dot(h, h.yzx + 33.33);
    return fract((h.x + h.y) * h.z);
}

float cloudField(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = smoothstep(vec2(0), vec2(1), fract(p));
    return mix(mix(cloudHash(i), cloudHash(i + vec2(1, 0)), f.x),
               mix(cloudHash(i + vec2(0, 1)), cloudHash(i + 1.0), f.x), f.y);
}

float cloudCover(vec2 xz)
{
    vec2 p = xz / 640.0 + vec2(8.7, 5.2);
    return .66 * cloudField(p) + .34 * cloudField(p * 2.37)
         + clouds.x - .5 + .11 * weather.y;
}

// A low-frequency projection gives soft moving penumbrae on the street.
// Average the column at two heights, especially important near sunset.
float cloudTransmission(vec3 point)
{
    if (clouds.x == 0.0)
        return 1.0;
    vec2 slope = sun.xz / max(sun.y, .04);
    vec2 entry = point.xz - clouds.yz + slope * (cloudBase - point.y);
    float cover = .5 * (cloudCover(entry + slope * (.18 * cloudDepth)) +
                        cloudCover(entry + slope * (.65 * cloudDepth)));
#if defined(GLTF_MATERIAL) || defined(GLTF_CLOUD_VOLUME)
    // Keep the soft two-height projection independent of the scene shadow atlas.
    float opacity = smoothstep(.34, .67, cover);
    return exp(-clouds.w * 65.0 * opacity);
#else
    return mix(1.0, .24, smoothstep(.34, .67, cover));
#endif
}

mat3x2 cloudLightBasis()
{
    vec3 right = normalize(cross(vec3(0, 1, 0), sun.xyz));
    return transpose(mat2x3(right, cross(sun.xyz, right)));
}
