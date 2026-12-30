#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec3 cameraPosition;
    layout(offset=16) float tessLevel;
    layout(offset=32) int adaptive;
    layout(offset=48) mat4 viewProjection;
    layout(offset=112) float displacement;
    layout(offset=128) int wireframePass;
};


layout(location=1) in vec3 worldPosition;

layout(location=2) in vec3 worldNormal;

layout(location=3) in vec2 surfaceUV;

layout(location=0) out vec4 color;
void main() {
    if (wireframePass != 0) { color = vec4(0.03, 0.04, 0.05, 1.0); return; }
    vec3 light = normalize(vec3(3.0, 6.0, 4.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    vec3 base = mix(vec3(0.16, 0.28, 0.12), vec3(0.60, 0.48, 0.31), clamp(worldPosition.y * 0.5, 0.0, 1.0));
    color = vec4(base * (0.25 + 0.75 * diffuse), 1.0);
}
