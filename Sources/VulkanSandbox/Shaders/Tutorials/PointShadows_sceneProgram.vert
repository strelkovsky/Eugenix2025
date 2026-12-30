#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
    layout(offset=144) vec3 tint;
    layout(offset=160) float farPlane;
    layout(offset=176) float bias;
    layout(offset=192) float pcfRadius;
    layout(offset=208) float screenWidth;
    layout(offset=224) int shadowsEnabled;
    layout(offset=240) int usePCF;
    layout(offset=256) int viewMode;
    layout(offset=272) int marker;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;

layout(location=0) out vec3 worldPosition;
layout(location=1) out vec3 worldNormal;
void projectVertex() {
    vec4 p = model * vec4(position,1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * p;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
