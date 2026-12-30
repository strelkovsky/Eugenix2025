#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
};


layout(location=0) in vec3 localPosition;

layout(location=0) out vec4 color;
void main()
{
    float shade = 0.65 + 0.35 * (localPosition.y * 0.5 + 0.5);
    color = vec4(tint * shade, 1.0);
}
