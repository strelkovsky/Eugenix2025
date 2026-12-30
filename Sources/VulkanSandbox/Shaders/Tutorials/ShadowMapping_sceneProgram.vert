#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 lightViewProjection;
    layout(offset=192) vec3 lightDirection;
    layout(offset=208) vec3 tint;
    layout(offset=224) float depthBias;
    layout(offset=240) float pcfRadius;
    layout(offset=256) float screenWidth;
    layout(offset=272) int slopeBias;
    layout(offset=288) int usePCF;
    layout(offset=304) int viewMode;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;

layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 worldNormal;

layout(location=2) out vec4 lightClip;
void projectVertex() {
    vec4 world = model * vec4(position,1.0);
    worldPos = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    lightClip = lightViewProjection * world;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
