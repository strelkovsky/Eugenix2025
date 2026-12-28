struct Transform
{
    mat4 world;
    vec4 normalX, normalY;
    vec3 normalZ;
    uint materialIndex;
    // Wind XZ, root Y, reciprocal height. Grass (w < 0) roots are at zero,
    // so z stores the previous elevation delta in tuft space. Morphing ground
    // uses (current level, previous level, 1, 0) instead of wind.
    vec4 bend;
};

// Piecewise linear weights on the two consecutive LOD intervals.
vec3 terrainWeights(float level)
{
    return max(vec3(0), 1.0 - abs(vec3(0, 1, 2) - level));
}

// Project a world-space displacement ball onto each local axis, even under shear.
vec3 windPadding(Transform t)
{
    if (t.bend.w == 0.0)
        return vec3(0);
    return .13 * length(t.bend.xy) * vec3(length(t.normalX.xyz), length(t.normalY.xyz), length(t.normalZ));
}

// Eight horizontal views, six elevated views and two poles. The index is
// selected once during compaction, then shared by depth, colour and motion.
mat3 groveFrame(uint index)
{
    float angle = 6.283185307 * (index < 8u ? float(index) / 8.0 : float(index - 8u) / 6.0);
    vec3 front = index >= 14u ? vec3(0, index == 14u ? 1.0 : -1.0, 0) :
                 normalize(vec3(sin(angle), index < 8u ? 0.0 : 1.0, cos(angle)));
    vec3 right = index >= 14u ? vec3(1, 0, 0) : vec3(cos(angle), 0, -sin(angle));
    return mat3(right, cross(front, right), front);
}

// Shared by individually culled trees and the batched distant forest.
uint groveTile(vec3 local)
{
    uint best = 0;
    float score = -1.0;
    for (uint i = 0; i < 16; ++i)
    {
        float facing = dot(local, groveFrame(i)[2]);
        if (facing > score)
        {
            score = facing;
            best = i;
        }
    }
    return best;
}
