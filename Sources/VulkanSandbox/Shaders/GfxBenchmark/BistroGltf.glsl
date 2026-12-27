layout(location = 3) flat in uint mirrored;

// Shared MaterialFactors prefix in the SSBO and push constant variants.
#ifdef GLTF_BINDLESS
layout(location = 4) flat in uint materialIndex;
struct GltfMaterial
#else
layout(push_constant) uniform GltfMaterial
#endif
{
    vec4 baseColor;
    vec4 emissionCutoff;
    vec4 surface;
    uvec4 flags;
#ifdef GLTF_BINDLESS
    uvec4 maps;
    vec4 lighting;
};
layout(std430, binding = 1) readonly buffer GltfMaterials { GltfMaterial gltfMaterials[]; };
layout(set = 1, binding = 0) uniform sampler2D gltfTextures[512];
#define gltf gltfMaterials[materialIndex]
#define albedo gltfTextures[nonuniformEXT(gltf.maps.x)]
#define normals gltfTextures[nonuniformEXT(gltf.maps.y)]
#define properties gltfTextures[nonuniformEXT(gltf.maps.z)]
#define emission gltfTextures[nonuniformEXT(gltf.maps.w)]
#define occlusion gltfTextures[nonuniformEXT(gltf.flags.w)]
#else
} gltf;
#endif

bool rejectGltfSurface(float alpha)
{
    return (gltf.flags.x == 0u && (gl_FrontFacing == (mirrored != 0u))) ||
           alpha * gltf.baseColor.a < gltf.emissionCutoff.w;
}
