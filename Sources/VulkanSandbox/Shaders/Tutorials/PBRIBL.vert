#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float environmentIntensity;
    layout(offset=144) int iblMode;
    layout(offset=160) vec3 cameraPosition;
    layout(offset=176) vec3 albedo;
    layout(offset=192) vec3 lightPosition;
    layout(offset=208) float lightIntensity;
    layout(offset=224) float metallic;
    layout(offset=240) float roughness;
    layout(offset=256) float exposure;
    layout(offset=272) int displayMode;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec3 worldNormal;

void projectVertex()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
