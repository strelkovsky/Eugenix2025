struct Batch
{
    vec4 center;
    vec3 extents;
    uint materialIndex;
    uvec4 range; // first candidate, candidate count, first index, index count
    uvec4 lodIndices; // (first, count) for each simplified level
    vec4 lodErrors;  // xy: local-space errors, z: terrain, w: transition index count or -(atlas material + 1)
};

struct Command
{
    uint indexCount, instanceCount, firstIndex;
    int vertexOffset;
    uint firstInstance;
};

layout(std140, binding = 0) uniform Cull
{
    vec4 planes[24]; // Three orthographic tiles (ZO), camera (NO).
    // XY: candidates and commands per view. ZW: Hi-Z dimensions or, for
    // planar reflections, unculled source offset and grass prepass flag.
    uvec4 config;
    mat4 cameraVP;
    vec4 eyeLod;     // world-space eye, pixel budget / focal length in pixels
    float hysteresis, fadeStep;
    uint fadeBase;   // first extra command slot for transition counts, zero for discrete LOD
    uint resetLod;
    vec4 limits;  // XYZ shadow LOD limits, W tile count.
    uvec4 jobs[7]; // Command list, logical view, tile, static pass.
    float impostorRatio; // Maximum projected size divided by the camera focal length.
    uint forestTree; // One-based near tree material, zero without a forest.
};

// An oblique projection of the canopy can extend beyond its rest AABB.
// Bound its orthographic disk about the trunk, even in a two-level fade.
vec3 cameraExtent(Batch batch)
{
    if (batch.lodErrors.w >= 0.0 || eyeLod.w <= 0.0)
        return batch.extents;
    vec3 offset = abs(vec3(batch.center.x, 0, batch.center.z));
    return offset + vec3(1.12 * length(batch.extents + offset));
}

// Both command lists have the same stride. Only enabled views need extra transform slices.
uint tileSlices() { return limits.x > 0.0 ? 3u : 1u; }
uint shadowSlices() { return uint(limits.w) * tileSlices(); }
uint cameraSlices() { return eyeLod.w > 0.0 ? 3u : 1u; }
uint lodStride() { return max(tileSlices(), cameraSlices()); }
uint sourceOffset() { return (shadowSlices() + 2 * cameraSlices()) * config.x; }

layout(push_constant) uniform CullPass
{
    // x: regular / early / late, z: terrain overlay (LOD pass: first batch),
    // w: split static and dynamic casters.
    layout(offset = 96) ivec4 mode;
};
#define resetHistory (mode.y != 0)
const uint dynamicCaster = 0x80000000u;

uvec4 cullJob()
{
    return mode.x == 2 ? uvec4(2, 2, 0, 0) : jobs[gl_WorkGroupID.y];
}

// Both passes compact blocks of 64 lanes in source order without subgroup size assumptions.
shared uint masks[2];

uint compactIndex(bool keep, inout uint count)
{
    uint lane = gl_LocalInvocationID.x;
    if (lane < 2)
        masks[lane] = 0;
    barrier();

    uint bit = 1u << (lane & 31u);
    if (keep)
        atomicOr(masks[lane >> 5], bit);
    barrier();

    uint lo = masks[0], hi = masks[1];
    uint rank = lane < 32 ? bitCount(lo & (bit - 1u))
                          : bitCount(lo) + bitCount(hi & (bit - 1u));
    uint index = count + rank;
    count += bitCount(lo) + bitCount(hi);
    barrier();
    return index;
}
