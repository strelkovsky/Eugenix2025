#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float displacement;
};


layout(location=0) in vec3 fragmentColor;

layout(location=0) out vec4 color;

void main()
{
    color = vec4(fragmentColor, 1.0);
}
