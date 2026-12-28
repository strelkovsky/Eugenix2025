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
