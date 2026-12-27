#version 460
#ifdef GLTF_BINDLESS
#extension GL_EXT_nonuniform_qualifier : require
#endif
#ifdef GLTF_MATERIAL
#include "BistroGltf.glsl"
#endif
#ifndef GLTF_BINDLESS
layout(binding = 5) uniform sampler2D albedo;
#endif
layout(location = 0) in vec2 uv;

void main()
{
#ifdef GLTF_MATERIAL
    if (rejectGltfSurface(texture(albedo, uv).a))
#else
    if (texture(albedo, uv).a < .38)
#endif
        discard;
}
