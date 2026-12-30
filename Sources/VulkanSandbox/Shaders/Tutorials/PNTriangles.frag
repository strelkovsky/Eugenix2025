#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float tessLevel;
    layout(offset=16) mat4 world;
    layout(offset=80) mat4 viewProjection;
    layout(offset=144) int pnEnabled;
    layout(offset=160) vec3 objectColor;
    layout(offset=176) int wireframePass;
};


layout(location=1) in vec3 worldPosition;

layout(location=2) in vec3 worldNormal;

layout(location=0) out vec4 color;
void main() {
    if (wireframePass != 0) { color = vec4(0.025, 0.03, 0.04, 1.0); return; }
    vec3 light = normalize(vec3(2.0, 4.0, 6.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    color = vec4(objectColor * (0.25 + 0.75 * diffuse), 1.0);
}
