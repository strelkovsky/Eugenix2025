#version 460

// Both transforms use Vulkan depth. Keep the last genuine capture intact:
// a warped pixel is never used as input for the next reprojection.
layout(std140, binding = 0) uniform MirrorHistory
{
    mat4 toHistory;
    mat4 toCurrent;
    vec4 waterPlane; // World water plane in current mirror clip space.
};
layout(binding = 5) uniform sampler2D historyColour;
layout(binding = 6) uniform sampler2D historyDepth;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

bool inside(vec2 p)
{
    return all(greaterThanEqual(p, vec2(0))) && all(lessThan(p, vec2(1)));
}

// For a fixed destination pixel the old UV is linear in *old* device Z.
// Look up the depth, correct parallax, then check whether the recovered
// surface actually projects to this pixel. Never stretch a silhouette
// across a disocclusion. Missing coverage falls back to the live sky.
void gatherSurface(vec2 seed, vec2 farUV, float farZ, vec2 slope, vec2 size,
                   inout float bestZ, inout vec2 bestUV)
{
    vec2 p = seed;
    for (int i = 0; i < 2; ++i)
    {
        if (!inside(p))
            return;
        float z = textureLod(historyDepth, p, 0).r;
        if (z >= 1.0)
            return;
        p = farUV + slope * (z - farZ);
    }
    if (!inside(p))
        return;

    float z = textureLod(historyDepth, p, 0).r;
    if (z >= 1.0)
        return;
    vec4 clip = toCurrent * vec4(p * 2.0 - 1.0, z, 1.0);
    if (clip.w <= 0.0 || clip.z < 0.0 || clip.z >= bestZ * clip.w)
        return;
    vec2 error = (.5 * (clip.xy / clip.w + 1.0) - uv) * size;
    if (dot(error, error) > 1.0)
        return;
    bestZ = clip.z / clip.w;
    bestUV = p;
}

void main()
{
    result = vec4(0);
    vec2 xy = uv * 2.0 - 1.0;
    vec4 farPoint = toHistory * vec4(xy, 1, 1);
    vec4 dz = toHistory[2];
    float determinant = dz.z * farPoint.w - farPoint.z * dz.w;
    if (farPoint.w <= 0.0 || abs(determinant) < 1e-6)
        return;
    vec2 farUV = .5 * (farPoint.xy / farPoint.w + 1.0);
    vec2 slope = .5 * (dz.xy * farPoint.w - farPoint.xy * dz.w) / determinant;
    float farZ = farPoint.z / farPoint.w;
    vec2 size = vec2(textureSize(historyDepth, 0));
    vec2 hit = vec2(0);
    float closest = 1.0;
    gatherSurface(farUV, farUV, farZ, slope, size, closest, hit);

    // Search from the water intersection as well. A nearby bank or tree
    // can move in front of distant geometry under camera translation.
    if (abs(waterPlane.z) > 1e-6)
    {
        float planeZ = -(dot(waterPlane.xy, xy) + waterPlane.w) / waterPlane.z;
        if (planeZ > 0.0 && planeZ < 1.0)
        {
            vec4 entry = farPoint + (planeZ - 1.0) * dz;
            vec2 nearUV = .5 * (entry.xy / max(entry.w, 1e-6) + 1.0);
            vec2 span = (nearUV - farUV) * size;
            if (dot(span, span) > 1.0)
                gatherSurface(nearUV, farUV, farZ, slope, size, closest, hit);
        }
    }
    if (closest < 1.0)
        result = textureLod(historyColour, hit, 0);
}
