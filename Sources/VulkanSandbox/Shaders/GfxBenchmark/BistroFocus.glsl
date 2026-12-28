layout(std140, binding = 0) uniform FocusFrame
{
    vec4 lens;   // 1 / focus, pupil radius in pixels, maximum radius in pixels, highlight boost.
    vec4 planes; // 1 / near, 1 / far, motion depth and HDR output, hexagonal aperture.
    vec4 focusDisplay; // Exposure, auto exposure, visualize CoC, recover background.
};

// Signed circle of confusion radius, in full-resolution pixels. Sky is at infinity.
float cocRadius(sampler2D depths, ivec2 pixel)
{
    vec4 sampleValue = texelFetch(depths, pixel, 0);
    float invZ = sampleValue.r < 1.0 ? mix(planes.x, planes.y, sampleValue.r) : 0.0;
    if (planes.z > 0.0)
    {
#ifdef GLTF_DOF
        // TSR exports glTF velocity with signed current depth in W.
        float depth = abs(sampleValue.w);
#else
        float depth = abs(sampleValue.z);
#endif
        invZ = depth > 0.0 ? 1.0 / depth : 0.0;
    }
    return clamp(lens.y * (lens.x - invZ), -lens.z, lens.z);
}
