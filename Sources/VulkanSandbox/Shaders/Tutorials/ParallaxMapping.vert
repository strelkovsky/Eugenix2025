#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 cameraPosition;
    layout(offset=144) vec3 lightPosition;
    layout(offset=160) float normalStrength;
    layout(offset=176) float heightScale;
    layout(offset=192) int parallaxMode;
    layout(offset=208) int layerCount;
    layout(offset=224) float screenWidth;
    layout(offset=240) int viewMode;
    layout(offset=256) int showPattern;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texCoord;
layout(location = 3) in vec3 tangent;
layout(location = 4) in float handedness;

layout(location=0) out vec3 worldPosition;

layout(location=1) out vec2 uv;

layout(location=2) out vec3 worldNormal;

layout(location=3) out vec3 worldTangent;

layout(location=4) out float tangentSign;

void projectVertex()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    worldTangent = mat3(model) * tangent;
    tangentSign = handedness * sign(determinant(mat3(model)));
    uv = texCoord;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
