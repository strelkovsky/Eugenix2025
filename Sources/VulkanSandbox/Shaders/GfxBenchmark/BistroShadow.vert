#version 460
#include "Bistro.glsl"

#ifdef PACKED_VERTICES
layout(location = 0) in uvec4 vertex;
#else
layout(location = 0) in vec3 position;
layout(location = 2) in vec2 coordinates;
#endif
layout(location = 0) out vec2 uv;

void main()
{
#ifdef PACKED_VERTICES
    vec3 position = decodePosition(vertex);
    uv = decodeUV(vertex);
#else
    uv = coordinates;
#endif
    gl_Position = lightVP * vec4(position, 1);
}
