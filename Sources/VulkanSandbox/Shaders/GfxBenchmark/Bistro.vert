#version 460
#include "Bistro.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 coordinates;
layout(location = 0) out vec3 world;
layout(location = 1) out vec3 geometric;
layout(location = 2) out vec2 uv;

void main()
{
    world = position;
    geometric = normal;
    uv = coordinates;
    gl_Position = vp * vec4(world, 1);
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
