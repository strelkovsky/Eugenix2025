layout(std140, binding = 0) uniform ShutterFrame
{
    vec4 shutter; // Half exposure in frames, preview scale, max radius, sample pairs.
    vec4 display; // HDR output, manual exposure, auto exposure, reserved.
};

// XY is the half-trail in render pixels. Independent test motion uses a fixed time step.
vec2 halfTrail(vec4 velocity)
{
    if (velocity.w < 0.0)
        return vec2(0);
    vec2 v = velocity.xy * shutter.x * (velocity.z < 0.0 ? 1.0 : shutter.y);
    return v * min(1.0, shutter.z / max(.001, length(v)));
}
