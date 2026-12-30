#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;
void main() {
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(world))) * normal;
    gl_Position = viewProjection * p;
}
