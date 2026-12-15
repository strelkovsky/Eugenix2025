// Shared scratch for one material at a time. Only the counters and group summaries persist.
layout(std430, binding = 1) buffer Coverage
{
    uint opaque;
    uint unknown;
    uint summary[256];
    uint tiles[];
};
layout(binding = 5) uniform sampler2D albedo;
layout(push_constant) uniform Bake
{
    layout(offset = 80) uint firstIndex;
    layout(offset = 96) uvec4 job; // Packed output triangle base, count, descriptor word offset, material group.
};

ivec2 tileCount()
{
    return (textureSize(albedo, 0) + 3) / 4;
}
