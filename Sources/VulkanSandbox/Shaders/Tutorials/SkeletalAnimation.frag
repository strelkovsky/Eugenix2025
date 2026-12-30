#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 bones[2];
    layout(offset=192) int bindPose;
    layout(offset=208) int viewWeights;
};


layout(location=0) in vec3 worldNormal;

layout(location=1) in float weight;

layout(location=0) out vec4 color;
void main()
{
    vec3 base = viewWeights != 0 ? mix(vec3(0.1, 0.4, 1.0), vec3(1.0, 0.3, 0.05), weight)
                                 : vec3(0.7, 0.55, 0.3);
    float diffuse = max(dot(normalize(worldNormal), normalize(vec3(0.3, 0.7, 1.0))), 0.0);
    color = vec4(base * (0.25 + 0.75 * diffuse), 1.0);
}
