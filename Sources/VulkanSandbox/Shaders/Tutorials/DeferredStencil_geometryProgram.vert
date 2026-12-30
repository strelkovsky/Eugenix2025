#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;

layout(location=2) out vec2 texCoord;
void projectVertex() {
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(world))) * normal;
    texCoord = uv;
    gl_Position = viewProjection * p;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
