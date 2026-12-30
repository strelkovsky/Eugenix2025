#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 model;
    layout(offset=128) float clearcoatFactor;
    layout(offset=144) float clearcoatRoughness;
    layout(offset=160) int useClearcoatNormal;
    layout(offset=176) int splitView;
    layout(offset=192) float screenWidth;
    layout(offset=208) vec4 baseColorFactor;
    layout(offset=224) float metallicFactor;
    layout(offset=240) float roughnessFactor;
    layout(offset=256) vec3 cameraPosition;
    layout(offset=272) float lightIntensity;
    layout(offset=288) float environmentIntensity;
    layout(offset=304) float exposure;
    layout(offset=320) int displayMode;
    layout(offset=336) int useNormalMap;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texcoord;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;

layout(location=2) out vec2 uv;

void projectVertex()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    uv = texcoord;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
