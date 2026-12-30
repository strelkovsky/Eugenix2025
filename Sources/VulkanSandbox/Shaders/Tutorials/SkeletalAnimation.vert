#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 bones[2];
    layout(offset=192) int bindPose;
    layout(offset=208) int viewWeights;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in float childWeight;

layout(location=0) out vec3 worldNormal;

layout(location=1) out float weight;
void projectVertex()
{
    mat4 skin = bindPose != 0 ? mat4(1.0) : bones[0] * (1.0 - childWeight) + bones[1] * childWeight;
    vec4 world = skin * vec4(position, 1.0);
    worldNormal = normalize(mat3(skin) * normal);
    weight = childWeight;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
