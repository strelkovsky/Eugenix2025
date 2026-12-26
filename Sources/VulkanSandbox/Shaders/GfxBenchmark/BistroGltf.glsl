// Same layout in the shadow and forward passes. See MaterialFactors.
layout(push_constant) uniform GltfMaterial
{
    vec4 baseColor;
    vec4 emissionCutoff;
    vec4 surface;
    uvec4 flags;
} gltf;

bool rejectGltfSurface(float alpha)
{
    return (gltf.flags.x == 0u && !gl_FrontFacing) ||
           alpha * gltf.baseColor.a < gltf.emissionCutoff.w;
}
