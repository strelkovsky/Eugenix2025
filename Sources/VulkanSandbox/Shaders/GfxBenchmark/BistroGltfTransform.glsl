struct Transform
{
    mat4 world;
    vec4 normalX, normalY;
    vec3 normalZ;
    uint materialIndex;
    vec4 bend; // Wind XZ scaled by amplitude, local root Y, reciprocal height (negative for scattered grass).
};

// Project a world-space displacement ball onto each local axis, even under shear.
vec3 windPadding(Transform t)
{
    if (t.bend.w == 0.0)
        return vec3(0);
    return .13 * length(t.bend.xy) * vec3(length(t.normalX.xyz), length(t.normalY.xyz), length(t.normalZ));
}
