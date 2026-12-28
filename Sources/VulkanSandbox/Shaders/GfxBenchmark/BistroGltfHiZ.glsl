layout(binding = 5) uniform sampler2D pyramid;

bool occluded(Batch batch, Transform t)
{
    vec2 lo = vec2(1.0), hi = vec2(-1.0);
    float nearest = 1.0;
    vec3 extent = cameraExtent(batch) + windPadding(t);
    for (uint corner = 0; corner < 8; ++corner)
    {
        vec3 side = mix(vec3(-1), vec3(1), notEqual(uvec3(corner) & uvec3(1, 2, 4), uvec3(0)));
        vec3 local = batch.center.xyz + side * extent;
        vec4 clip = cameraVP * (t.world * vec4(local, 1));
        // A projected box that crosses the eye or near plane is not a safe occlusion candidate.
        if (clip.w <= 1e-5 || clip.z <= -clip.w)
            return false;
        vec3 ndc = clip.xyz / clip.w;
        lo = min(lo, ndc.xy);
        hi = max(hi, ndc.xy);
        nearest = min(nearest, ndc.z * 0.5 + 0.5);
    }

    // Expand by a pixel. Level zero already covers 2x2 pixels in the positive Vulkan viewport.
    ivec2 last = ivec2(config.zw) - 1;
    ivec2 a = max(ivec2(floor((lo * 0.5 + 0.5) * vec2(config.zw))) - 1, ivec2(0));
    ivec2 b = min(ivec2(ceil((hi * 0.5 + 0.5) * vec2(config.zw))), last);
    if (any(greaterThan(a, b)))
        return false;

    // As in Bistro, choose the finest mip covering the rectangle with at most four texels.
    int span = max(b.x - a.x, b.y - a.y) + 1;
    int mip = clamp(findMSB(span - 1), 0, textureQueryLevels(pyramid) - 1);
    if (mip > 0 && all(lessThanEqual((b >> mip) - (a >> mip), ivec2(1))))
        --mip;
    ivec2 limit = textureSize(pyramid, mip) - 1;
    a = min(a >> (mip + 1), limit);
    b = min(b >> (mip + 1), limit);
    float farthest = max(max(texelFetch(pyramid, a, mip).r, texelFetch(pyramid, b, mip).r),
                         max(texelFetch(pyramid, ivec2(a.x, b.y), mip).r,
                             texelFetch(pyramid, ivec2(b.x, a.y), mip).r));
    return nearest > farthest + 0.00001;
}
