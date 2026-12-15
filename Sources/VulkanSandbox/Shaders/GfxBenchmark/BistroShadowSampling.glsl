layout(push_constant) uniform Sampling
{
    mat4 model;
    vec4 color;
    vec4 params; // Radius tangent, R2 phase, parity (+1 even, -1 odd, 0 full).
};

// Both passes dispatch ceil(width / 2) columns. Their destinations are disjoint.
ivec2 shadowPixel(bool fill)
{
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    if (params.w != 0.0)
    {
        int parity = int(params.w < 0.0) ^ int(fill);
        pixel.x = 2 * pixel.x + ((pixel.y ^ parity) & 1);
    }
    return pixel;
}
