#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
    layout(offset=144) vec3 objectColor;
    layout(offset=160) int unlit;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;
void main() {
    float diffuse = max(dot(normalize(worldNormal), normalize(lightPosition - worldPosition)), 0.0);
    color = vec4(objectColor * (unlit != 0 ? 1.0 : 0.18 + 0.82 * diffuse), 1.0);
}
