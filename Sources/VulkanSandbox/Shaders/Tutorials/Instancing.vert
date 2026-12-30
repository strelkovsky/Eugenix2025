#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 singleWorld;
    layout(offset=128) int instanced;
    layout(offset=144) int singleIndex;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in mat4 instanceWorld;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;

layout(location=2) flat out int instanceIndex;
void projectVertex() {
    mat4 world = instanced != 0 ? instanceWorld : singleWorld;
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = normalize(mat3(world) * normal);
    instanceIndex = instanced != 0 ? gl_InstanceIndex : singleIndex;
    gl_Position = viewProjection * p;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
