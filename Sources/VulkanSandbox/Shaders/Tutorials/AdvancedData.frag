#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float xOffset;
};


layout(location=0) in vec3 colorValue;

layout(location=0) out vec4 color;
void main() { color=vec4(colorValue,1); }
