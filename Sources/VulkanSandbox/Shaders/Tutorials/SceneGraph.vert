#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
};


layout(location = 0) in vec3 position;

layout(location=0) out vec3 localPosition;
void projectVertex()
{
    localPosition = position;
    gl_Position = viewProjection * model * vec4(position, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
