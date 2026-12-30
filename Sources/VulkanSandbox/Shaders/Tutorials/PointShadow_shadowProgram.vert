#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 lightViewProjection;
    layout(offset=128) vec3 lightPosition;
};


layout(location=0) in vec3 position;

layout(location=0) out vec3 worldPosition;
void projectVertex() {
    vec4 p = model * vec4(position,1.0);
    worldPosition = p.xyz;
    gl_Position = lightViewProjection * p;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
