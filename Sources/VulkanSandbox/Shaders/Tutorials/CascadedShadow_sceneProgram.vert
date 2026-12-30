#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 view;
    layout(offset=128) mat4 projection;
    layout(offset=192) mat4 lightVP[4];
    layout(offset=448) vec3 lightDirection;
    layout(offset=464) vec3 tint;
    layout(offset=480) vec2 splitDistances;
    layout(offset=496) float farDistance;
    layout(offset=512) float bias;
    layout(offset=528) bool pcf;
    layout(offset=544) bool singleMap;
    layout(offset=560) bool showCascades;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;

layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 worldNormal;

layout(location=2) out float viewDepth;
void projectVertex() {
    vec4 world=model*vec4(position,1.0);
    worldPos=world.xyz;
    worldNormal=transpose(inverse(mat3(model)))*normal;
    vec4 vp=view*world;
    viewDepth=-vp.z;
    gl_Position=projection*vp;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
