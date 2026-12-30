#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
    layout(offset=144) int checker;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 localPosition;

layout(location=1) out vec3 worldNormal;

void projectVertex()
{
    localPosition = position;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * model * vec4(position, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
