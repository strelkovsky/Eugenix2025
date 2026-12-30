#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
};


layout(location=0) out vec4 color;
void main() { color = vec4(1.0, 0.05, 0.015, 1.0); }
