#version 460
#include "common.glsl"
layout(binding = 11) uniform samplerCube sky;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main()
{
    vec4 farPlane = frame.inverseVP * vec4(uv * 2 - 1, 1, 1);
    vec3 d = normalize(farPlane.xyz / farPlane.w - frame.eye.xyz);
    color = texture(sky, d);
}
