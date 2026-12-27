#version 460
#include "Bistro.glsl"

#include "BistroGltfTransform.glsl"

layout(std430, binding = 2) readonly buffer TransformStream
{
    Transform transforms[];
};

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 coordinates;
layout(location = 3) flat out uint mirrored;
layout(location = 5) flat out int lodMask;
#ifdef GLTF_BINDLESS
layout(location = 4) flat out uint materialIndex;
#endif

#ifdef SHADOW_PASS
layout(location = 0) out vec2 uv;
#else
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 world;
layout(location = 1) out vec3 geometric;
layout(location = 2) out vec2 uv;
#endif

void main()
{
    Transform t = transforms[gl_InstanceIndex];
    precise vec4 p = t.world * vec4(position, 1.0);
    lodMask = int(t.normalY.w);
    mirrored = t.normalX.w < 0.0 ? 1u : 0u;
#ifdef GLTF_BINDLESS
    materialIndex = t.materialIndex;
#endif
    uv = coordinates;
#if defined(SHADOW_PASS) && !defined(CAMERA_DEPTH)
    gl_Position = lightVP * p;
#else
#ifndef CAMERA_DEPTH
    world = p.xyz;
    geometric = normalize(mat3(t.normalX.xyz, t.normalY.xyz, t.normalZ.xyz) * normal);
#endif
    gl_Position = vp * p;
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
#endif
}
