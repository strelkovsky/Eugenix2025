#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 projectorViewProjection;
    layout(offset=192) vec3 projectorPosition;
    layout(offset=208) vec3 tint;
    layout(offset=224) float intensity;
    layout(offset=240) float depthBias;
    layout(offset=256) int projectionEnabled;
    layout(offset=272) int useOcclusion;
    layout(offset=288) int displayMode;
    layout(offset=304) int splitView;
    layout(offset=320) float screenWidth;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;

layout(location=2) out vec4 projectorClip;

void projectVertex()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    projectorClip = projectorViewProjection * world;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
