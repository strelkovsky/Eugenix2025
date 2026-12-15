#version 460
#include "Bistro.glsl"

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 coordinates;
layout(location = 0) out vec2 uv;

void main()
{
    uv = coordinates;
    gl_Position = lightVP * vec4(position, 1);
}
