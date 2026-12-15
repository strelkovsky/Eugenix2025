#version 460
#include "Bistro.glsl"

#ifdef PACKED_VERTICES
layout(location = 0) in uvec4 vertex;
#else
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 coordinates;
#endif
layout(location = 0) out vec3 world;
layout(location = 1) out vec3 geometric;
layout(location = 2) out vec2 uv;
#ifdef BINDLESS
layout(location = 3) flat out uint materialIndex;
#endif

void main()
{
#ifdef BINDLESS
    materialIndex = uint(gl_InstanceIndex);
#endif
#ifdef PACKED_VERTICES
    world = decodePosition(vertex);
    geometric = decodeNormal(vertex);
    uv = decodeUV(vertex);
#else
    world = position;
    geometric = normal;
    uv = coordinates;
#endif
    gl_Position = vp * vec4(world, 1);
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
