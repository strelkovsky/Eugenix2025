layout(std140, binding = 0) uniform ShutterFrame
{
    vec4 shutter; // Half exposure in frames, preview scale, max radius, sample pairs.
#ifdef GLTF_BLUR
    vec4 raster; // Current minus previous jitter (UV), inverse extent.
    mat4 skyToPrevious;
#else
    vec4 display; // HDR output, manual exposure, auto exposure, reserved.
#endif
};

vec4 readVelocity(sampler2D motion, ivec2 pixel)
{
    vec4 v = texelFetch(motion, pixel, 0);
#ifdef GLTF_BLUR
    // Convert jittered glTF reprojection UVs to signed displacement in pixels.
    if (v.w != 0.0)
        return vec4((v.xy + raster.xy) / raster.zw, v.w, v.z > 0.0 ? v.z : -1.0);

    // Background rays rotate with the camera, but never translate.
    vec2 ndc = (vec2(pixel) + .5) * raster.zw * 2.0 - 1.0;
    vec4 old = skyToPrevious * vec4(ndc, 1, 1);
    if (old.w <= 0.0 || any(greaterThan(abs(old.xy), vec2(old.w))))
        return vec4(0, 0, 0, -1);
    return vec4(.5 * (old.xy / old.w - ndc) / raster.zw, 0, 0);
#else
    return v;
#endif
}

// XY is the half-trail in render pixels. Independent test motion uses a fixed time step.
vec2 halfTrail(vec4 velocity)
{
    if (velocity.w < 0.0)
        return vec2(0);
    vec2 v = velocity.xy * shutter.x * (velocity.z < 0.0 ? 1.0 : shutter.y);
    return v * min(1.0, shutter.z / max(.001, length(v)));
}
