#version 460

layout(location = 0) out vec4 noisePair;

// Two adjacent Z slices per lookup. Shifting XY by (37,17) advances one slice.
float lattice(uvec2 p)
{
    p &= 255u;
    uint h = p.x + 256u * p.y;
    h ^= h >> 8;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float(h >> 8) / 16777216.0;
}

void main()
{
    uvec2 p = uvec2(gl_FragCoord.xy);
    noisePair = vec4(lattice(p), lattice(p + uvec2(37, 17)), 0, 1);
}
