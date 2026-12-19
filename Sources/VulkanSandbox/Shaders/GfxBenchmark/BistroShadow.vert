#version 460
#include "Bistro.glsl"
#include "BistroWind.glsl"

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
    vec3 world = position;
    if (wind.z > 0.0 && material.x != 0.0)
        world += windOffset(position, wind);
    gl_Position = lightVP * vec4(world, 1);
}
