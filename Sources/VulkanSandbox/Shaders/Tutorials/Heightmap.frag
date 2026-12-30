#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) float heightScale;
    layout(offset=80) int wireframePass;
};


layout(location=0) in vec3 worldNormal;

layout(location=1) in float height;

layout(location=0) out vec4 color;
void main()
{
    float light = 0.25 + 0.75 * max(dot(normalize(worldNormal), normalize(vec3(0.5, 1.0, 0.3))), 0.0);
    vec3 ground = mix(vec3(0.10, 0.25, 0.10), vec3(0.65, 0.60, 0.48), smoothstep(0.1, 2.0, height));
    color = vec4(wireframePass != 0 ? vec3(0.03) : ground * light, 1.0);
}
