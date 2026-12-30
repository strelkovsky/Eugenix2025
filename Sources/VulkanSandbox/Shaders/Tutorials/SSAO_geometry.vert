#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 view;
    layout(offset=128) mat4 projection;
    layout(offset=192) vec3 tint;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;

layout(location=0) out vec3 viewPosition;
layout(location=1) out vec3 viewNormal;
void projectVertex() {
    mat4 mv=view*model;
    vec4 p=mv*vec4(position,1.0);
    viewPosition=p.xyz;
    viewNormal=transpose(inverse(mat3(mv)))*normal;
    gl_Position=projection*p;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
