#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float normalLength;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexOut;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    vertexOut.worldPosition = world.xyz;
    vertexOut.worldNormal = normalize(transpose(inverse(mat3(model))) * normal);
    gl_Position = viewProjection * world;
}
