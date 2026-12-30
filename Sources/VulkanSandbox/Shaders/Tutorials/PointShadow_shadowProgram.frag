#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 lightViewProjection;
    layout(offset=128) vec3 lightPosition;
};


layout(location=0) in vec3 worldPosition;

layout(location=0) out float distanceToLight;
void main() { distanceToLight = length(worldPosition - lightPosition); }
